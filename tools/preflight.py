#!/usr/bin/env python3
"""Static preflight for the EDK2 platform (no build required).

Walks the platform DSC like the EDK2 build would and reports:
  * library classes that no INF resolves to,
  * INF files referenced but missing,
  * PCDs used by an INF but not declared in the packages that INF lists.

Usage: python3 tools/preflight.py   (или: make preflight; требуется make edk2-fetch)
Exit code is non-zero when problems are found.
"""
import glob
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))            # tools/
PROJ = os.path.dirname(HERE)                                 # корень проекта
EDK2 = os.path.join(PROJ, 'sources', 'edk2-core')            # tianocore/edk2 на запиненном коммите
PLATFORM = os.path.join(PROJ, 'sources', 'edk2-platforms')    # our platform (tracked in git)

ROOTS = [
    PLATFORM,
    EDK2,
]
DSC_FILES = [
    os.path.join(PLATFORM, 'Silicon/MediaTek/MediaTek.dsc.inc'),
    os.path.join(PLATFORM, 'Platform/BananaPi/BPI-R4/BPI_R4.dsc'),
]
FDF_FILES = [
    os.path.join(PLATFORM, 'Silicon/MediaTek/MT7988/MT7988.fdf'),
    os.path.join(PLATFORM, 'Silicon/MediaTek/FvCompactModules.fdf.inc'),
    os.path.join(PLATFORM, 'Silicon/MediaTek/FvMainAprioriDxe.fdf.inc'),
    os.path.join(PLATFORM, 'Silicon/MediaTek/FvMainModules.fdf.inc'),
    os.path.join(PLATFORM, 'Platform/BananaPi/BPI-R4/BPI_R4.Modules.fdf.inc'),
]
PLATFORM_DIR = 'Platform/BananaPi/BPI-R4'


def read(path):
    with open(path, encoding='utf-8', errors='replace') as f:
        return f.read()


def sections(text):
    out, cur = {}, None
    for line in text.splitlines():
        s = line.strip()
        if s.startswith('['):
            cur = s.strip('[]').replace(' ', '')
            out.setdefault(cur, [])
        elif cur and s and not s.startswith('#'):
            out[cur].append(s)
    return out


def resolve(path, fromdir=None):
    cands = []
    if os.path.isabs(path):
        cands = [path]
    else:
        if fromdir:
            cands.append(os.path.normpath(os.path.join(fromdir, path)))
        cands += [os.path.join(r, path) for r in ROOTS]
    for c in cands:
        if os.path.isfile(c):
            return c
    return None


def expand(s):
    return s.replace('$(PLATFORM_DIRECTORY)', PLATFORM_DIR)


def check_dec_includes(problems):
    """Every directory a DEC lists in [Includes] must exist and be non-empty.

    The EDK2 DEC parser refuses to load a package whose include directory is
    missing; the usual cause is an uninitialised submodule (mipisyst, brotli,
    libspdm, ...). An uninitialized submodule exists as an empty directory,
    so the check looks for content, not just for the directory.
    """
    packages = [EDK2, PLATFORM] + glob.glob(EDK2 + '/*') + glob.glob(PLATFORM + '/*/*')
    for pkg in packages:
        dec = os.path.join(pkg, os.path.basename(pkg) + '.dec')
        if not os.path.isfile(dec):
            continue
        in_includes = False
        for raw in read(dec).splitlines():
            line = raw.split('#')[0].strip()
            if line.startswith('['):
                in_includes = line.strip('[]').split('.')[0].strip() == 'Includes'
                continue
            if not in_includes or not line:
                continue
            d = os.path.join(pkg, line.replace('\\', '/'))
            if not os.path.isdir(d) or not os.listdir(d):
                problems.append('%s: [Includes] directory missing or empty: %s (uninitialized submodule?)' % (
                    os.path.relpath(dec, PROJ), line))


def guid_tuple(text):
    """The 16 bytes of a GUID written as '{ 0x.., 0x.., 0x.., { .. } }' (a DEC entry or a VFR
    literal) or as the 16 memory bytes in braces (a VOID* PCD)."""
    nums = [int(n, 16) for n in re.findall(r'0x([0-9a-fA-F]+)', text)]
    if len(nums) == 16 and all(n < 256 for n in nums):
        return bytes(nums)
    if len(nums) != 11 or any(n > 255 for n in nums[3:]):
        return None
    return (nums[0].to_bytes(4, 'little') + nums[1].to_bytes(2, 'little') + nums[2].to_bytes(2, 'little')
            + bytes(nums[3:]))


def guid_string_tuple(text):
    """The 16 bytes of a GUID written as 'XXXXXXXX-XXXX-XXXX-XXXX-XXXXXXXXXXXX' (an INF FILE_GUID)."""
    h = text.replace('-', '').lower()
    if not re.fullmatch(r'[0-9a-f]{32}', h):
        return None
    return (int(h[0:8], 16).to_bytes(4, 'little') + int(h[8:12], 16).to_bytes(2, 'little')
            + int(h[12:16], 16).to_bytes(2, 'little') + bytes.fromhex(h[16:]))


def check_device_tree(problems):
    """The device tree parts find each other by GUID in two places each: the RAW
    files of the overlays and of the base DTB (FILE_GUID of DeviceTree/*.inf)
    are named in BPI_R4.dec and in the PCD of the DSC, and the formsets carry
    their GUID as a literal for the VFR next to the DEC entry."""
    board = os.path.join(PLATFORM, PLATFORM_DIR)
    dec = read(os.path.join(board, 'BPI_R4.dec'))
    dec_guids = {name: guid_tuple(body) for name, body in
                 re.findall(r'^\s*(g\w+Guid)\s*=\s*(\{[^{}]*(?:\{[^}]*\})?[^}]*\})', dec, re.M)}

    # every source file an INF lists exists (a missing one is otherwise only caught by the build)
    for root in (os.path.join(PLATFORM, 'Silicon'), os.path.join(PLATFORM, 'Platform')):
        for dirpath, dirs, files in os.walk(root):
            for name in files:
                if not name.endswith('.inf'):
                    continue
                inf = os.path.join(dirpath, name)
                for src in sections(read(inf)).get('Sources', []):
                    rel = re.split(r'\||#', src.strip(), maxsplit=1)[0].strip()
                    if rel and not os.path.isfile(os.path.join(dirpath, *rel.split('/'))):
                        problems.append('%s: source file not found: %s' % (os.path.relpath(inf, PROJ), rel))

    # the overlays: FILE_GUID of each module == one entry of the DEC, and each entry used once
    used = {}
    for inf in sorted(glob.glob(os.path.join(board, 'DeviceTree', 'overlays', '*.inf'))):
        m = re.search(r'^\s*FILE_GUID\s*=\s*(\S+)', read(inf), re.M)
        fg = guid_string_tuple(m.group(1)) if m else None
        hits = [n for n, g in dec_guids.items() if n.startswith('gBpiR4DtOverlay') and g == fg]
        if not hits:
            problems.append('%s: FILE_GUID is no gBpiR4DtOverlay*Guid of BPI_R4.dec' % os.path.relpath(inf, PROJ))
        for n in hits:
            used.setdefault(n, []).append(inf)
    for n in dec_guids:
        if n.startswith('gBpiR4DtOverlay') and len(used.get(n, [])) != 1:
            problems.append('BPI_R4.dec: %s names %d overlay modules, must be one' % (n, len(used.get(n, []))))

    # the base DTB: FILE_GUID of DeviceTree/BpiR4.inf == PcdDeviceTreeFileGuid of the DSC
    base = os.path.join(board, 'DeviceTree', 'BpiR4.inf')
    m = re.search(r'^\s*FILE_GUID\s*=\s*(\S+)', read(base), re.M)
    d = re.search(r'PcdDeviceTreeFileGuid\s*\|\s*(\{[^}]*\})', read(DSC_FILES[1]))
    if not (m and d) or guid_string_tuple(m.group(1)) != guid_tuple(d.group(1)):
        problems.append('%s: FILE_GUID differs from PcdDeviceTreeFileGuid in %s' % (
            os.path.relpath(base, PROJ), os.path.relpath(DSC_FILES[1], PROJ)))

    # the formsets: the literal of the VFR header == the DEC entry the driver uses
    for header, macro, token in (('Drivers/BpiR4HiiDxe/BpiR4Hii.h', 'BPI_R4_FORM_SET_GUID', 'gBpiR4BoardFormSetGuid'),
                                 ('Drivers/BpiR4BoardOptionsDxe/BpiR4BoardOptions.h', 'BPI_R4_OPTIONS_FORM_SET_GUID',
                                  'gBpiR4BoardOptionsFormSetGuid')):
        h = os.path.join(board, header)
        m = re.search(r'#define\s+%s\s+(\{[^}]*\{[^}]*\}\s*\})' % macro, read(h))
        if not m or guid_tuple(m.group(1)) != dec_guids.get(token):
            problems.append('%s: %s differs from %s in BPI_R4.dec' % (os.path.relpath(h, PROJ), macro, token))

def main():
    problems = []
    check_dec_includes(problems)
    dsc = ''.join(read(f) for f in DSC_FILES)

    # Defaults coming from MdeLibs.dsc.inc
    libmap = {}

    def lib_types(section):
        # "LibraryClasses.common" -> None (every module type); "LibraryClasses.common.UEFI_DRIVER,
        # LibraryClasses.common.UEFI_APPLICATION" -> {"UEFI_DRIVER", "UEFI_APPLICATION"}; an
        # architecture-only section applies to every module type
        parts = [p.strip().split('.')[-1] for p in section.replace('LibraryClasses', '').split(',') if p.strip()]
        parts = [p for p in parts if p not in ('common', 'AARCH64', 'ARM', 'X64', 'IA32', 'RISCV64', 'LOONGARCH64')]
        return set(parts) or None

    def lib_add(section, k, v):
        k = k.strip()
        libmap[k] = v.strip()
        t = lib_types(section)
        if t is None:
            libtypes[k] = None
        elif libtypes.get(k, '') != '' and libtypes[k] is not None:
            libtypes[k] |= t
        elif k not in libtypes:
            libtypes[k] = set(t)

    libtypes = {}
    for sec, items in sections(read(os.path.join(EDK2, 'MdePkg/MdeLibs.dsc.inc'))).items():
        if sec.startswith('LibraryClasses'):
            for it in items:
                if '|' in it and not it.startswith('!'):
                    k, v = it.split('|', 1)
                    lib_add(sec, k, v)

    comps, overrides, cur = [], {}, None
    for sec, items in sections(dsc).items():
        if sec.startswith('LibraryClasses'):
            for it in items:
                if '|' in it and not it.startswith('!'):
                    k, v = it.split('|', 1)
                    lib_add(sec, k, v)
        if sec.startswith('Components'):
            for it in items:
                if re.match(r'^\S+\.inf\s*\{?$', it) and '|' not in it:
                    comps.append(expand(re.sub(r'\s*\{?$', '', it)))

    for ln in dsc.splitlines():
        s = ln.strip()
        if re.match(r'^\S+\.inf\s*\{?$', s) and '|' not in s and not s.startswith('#'):
            cur = expand(re.sub(r'\s*\{?$', '', s))
            overrides.setdefault(cur, {})
        elif cur and '|' in s and not s.startswith('#'):
            m = re.match(r'([\w.]+)\|(.+?\.inf)', s)
            if m:
                overrides[cur][m.group(1)] = expand(m.group(2))

    decs = {}
    for d in glob.glob(EDK2 + '/*/*.dec') + glob.glob(PLATFORM + '/*/*/*.dec') + \
            glob.glob(PLATFORM + '/*/*/*/*.dec'):   # board packages, e.g. Platform/BananaPi/BPI-R4
        decs[d] = read(d)

    seen, queue = set(), []

    def check_inf(path, ctx):
        if path in seen:
            return
        seen.add(path)
        d = os.path.dirname(path)
        sec = sections(read(path))
        pkgs = [resolve(p, d) for p in sec.get('Packages', [])]
        for p, pp in zip(sec.get('Packages', []), pkgs):
            if not pp:
                problems.append('%s: package not found: %s' % (os.path.relpath(path, PROJ), p))
        pkdec = []
        for pp in pkgs:
            if pp:
                # every .dec of the package directory: the package name and
                # the DEC file name may differ (BPI-R4 / BPI_R4.dec)
                for decf in glob.glob(os.path.dirname(pp) + '/*.dec'):
                    if decf in decs:
                        pkdec.append(decs[decf])
        for cls in sec.get('LibraryClasses', []):
            cls = cls.strip()
            if not cls or cls == 'NULL':
                continue
            over = (overrides.get(ctx, {}) if ctx else {}).get(cls)
            inst = over or libmap.get(cls)
            if inst and not over:
                mtype = next((d.split('=', 1)[1].strip() for d in sec.get('Defines', [])
                              if d.startswith('MODULE_TYPE')), None)
                t = libtypes.get(cls)
                # BASE modules are linked into a module of another type, which
                # is what resolves the class for them
                if mtype and mtype != 'BASE' and t is not None and mtype not in t:
                    problems.append('%s: library class %s is mapped for %s only, module is %s'
                                    % (os.path.relpath(path, PROJ), cls, ','.join(sorted(t)), mtype))
            if not inst:
                problems.append('%s: unresolved library class: %s' % (os.path.relpath(path, PROJ), cls))
                continue
            ip = resolve(inst)
            if not ip:
                problems.append('%s: library INF missing for %s: %s' % (os.path.relpath(path, PROJ), cls, inst))
            else:
                queue.append((ip, ctx))
        for sname in [k for k in sec if k.startswith('Pcd') or k.endswith('FeaturePcd')]:
            for tok in sec[sname]:
                tok = tok.split('##')[0].strip()
                if not tok or '|' in tok:
                    continue
                if not any(re.search(re.escape(tok) + r'\s*\|', x) for x in pkdec):
                    problems.append('%s: PCD not declared in its packages: %s' % (os.path.relpath(path, PROJ), tok))

        # GUIDs and protocols live in different sections of the DEC, and the
        # build rejects a [Guids] INF entry that is a protocol (16.12.2026,
        # Mt7988UsbDxe: "Value of Guid [...] is not found under [Guids]").
        for sname in ('Guids', 'Protocols'):
            for tok in sec.get(sname, []):
                tok = tok.split('##')[0].strip()
                if not tok or '|' in tok:
                    continue
                declared = False
                for decf in pkdec:
                    for m in re.finditer(r'\n\[\s*%s[^\]]*\](.*?)(?=\n\s*\[|\Z)' % sname, decf, re.S):
                        if re.search(r'^\s*' + re.escape(tok) + r'\s*=', m.group(1), re.M):
                            declared = True
                            break
                    if declared:
                        break
                if not declared:
                    problems.append('%s: %s is not declared under [%s] in its packages'
                                    % (os.path.relpath(path, PROJ), tok, sname))

    # Library instances mapped by the platform DSC are checked even when the
    # reference tree in its current (unpatched) state does not consume the
    # class yet: patches/edk2 adds consumers, not platform INFs.
    for cls, inst in sorted(libmap.items()):
        if inst.startswith(('Silicon/', 'Platform/')):
            ip = resolve(inst)
            if ip:
                queue.append((ip, None))
            else:
                problems.append('library INF missing for %s: %s' % (cls, inst))

    for c in comps:
        p = resolve(c)
        if not p:
            problems.append('component not found: %s' % c)
            continue
        check_inf(p, c)
    while queue:
        p, ctx = queue.pop()
        check_inf(p, ctx)

    # FDF: every INF must be built by the DSC
    def fdf_infs(path):
        out = []
        if not os.path.isfile(path):
            problems.append('FDF include missing: %s' % os.path.relpath(path, PROJ))
            return out
        for line in read(path).splitlines():
            m = re.match(r'\s*INF\s+(?:RuleOverride\s*=\s*\w+\s+)?(\S+\.inf)', line)
            if m:
                out.append(expand(m.group(1)))
        return out

    for f in FDF_FILES:
        for inf in fdf_infs(f):
            if inf not in comps:
                problems.append('%s: INF not in DSC [Components]: %s' % (os.path.relpath(f, PROJ), inf))

    # The reverse direction, learned the hard way on the board (13.12.2026):
    # Pcd.inf was in the DSC and in the apriori list, but not in the volume,
    # so no driver could ever satisfy its DEPEX.
    VOLUME_LISTS = [
        'Silicon/MediaTek/FvCompactModules.fdf.inc',
        'Silicon/MediaTek/FvMainModules.fdf.inc',
        'Platform/BananaPi/BPI-R4/BPI_R4.Modules.fdf.inc',
    ]
    APRIORI_LISTS = [
        'Silicon/MediaTek/FvMainAprioriDxe.fdf.inc',
    ]
    in_volume = set()
    for rel in VOLUME_LISTS:
        in_volume.update(fdf_infs(os.path.join(PLATFORM, rel)))
    for c in comps:
        if c not in in_volume:
            problems.append('component is not placed in any firmware volume (FDF): %s' % c)
    in_dxefv = set(fdf_infs(os.path.join(PLATFORM, 'Silicon/MediaTek/FvMainModules.fdf.inc')))
    in_dxefv |= set(fdf_infs(os.path.join(PLATFORM, 'Platform/BananaPi/BPI-R4/BPI_R4.Modules.fdf.inc')))
    for rel in APRIORI_LISTS:
        for inf in fdf_infs(os.path.join(PLATFORM, rel)):
            if inf not in in_dxefv:
                problems.append('%s: apriori entry is not in FvMain: %s' % (rel, inf))

    # Code ported from TF-A tends to bring TF-A only macros along. EDK2 has
    # BIT0..BIT63, not BIT(n) (13.12.2026: first build of MsdcDxe failed on it).
    TFA_MACROS = re.compile(r'\bBIT\s*\(\s*\d|\bBIT_32\s*\(|\bBIT_64\s*\(|\bGENMASK(_32|_64)?\s*\(|\bU\s*\(\s*0x')
    for root in (os.path.join(PLATFORM, 'Silicon'), os.path.join(PLATFORM, 'Platform')):
        for dirpath, dirs, files in os.walk(root):
            for name in files:
                if not name.endswith(('.c', '.h')):
                    continue
                path = os.path.join(dirpath, name)
                if os.sep + 'Snfi' + os.sep in path:
                    # vendored controller driver (TF-A), kept as is including its macro style
                    continue
                for no, line in enumerate(read(path).splitlines(), 1):
                    if line.lstrip().startswith('//') or line.lstrip().startswith('*'):
                        continue
                    m = TFA_MACROS.search(line)
                    if m:
                        problems.append('%s:%d: TF-A style macro %r, EDK2 uses BITn/...' % (
                            os.path.relpath(path, PROJ), no, m.group(0).strip()))

    # "implicit declaration of function" costs a build cycle on the board
    # loop. For platform sources, check that every library helper in use has
    # its header included by the translation unit (own includes plus the
    # includes of headers next to it).
    HELPER_HEADER = {
        'DevicePathLib.h': ('DevicePathNodeLength', 'SetDevicePathEndNode', 'SetDevicePathNodeLength',
                            'IsDevicePathEnd', 'DevicePathType', 'AppendDevicePathNode', 'DuplicateDevicePath',
                            'NextDevicePathNode'),
        'BaseMemoryLib.h': ('CopyGuid', 'CompareGuid', 'ZeroMem', 'SetMem', 'CopyMem', 'CompareMem', 'AsciiStrCpy'),
        'MemoryAllocationLib.h': ('AllocatePool', 'AllocateZeroPool', 'FreePool', 'AllocatePages', 'FreePages',
                                  'AllocateRuntimePool', 'ReallocatePool'),
        'IoLib.h': ('MmioRead8', 'MmioRead16', 'MmioRead32', 'MmioRead64', 'MmioWrite8', 'MmioWrite16',
                    'MmioWrite32', 'MmioWrite64', 'IoRead8', 'IoWrite8'),
        'TimerLib.h': ('MicroSecondDelay', 'NanoSecondDelay', 'GetPerformanceCounter', 'GetTimeInNanoSecond',
                       'GetPerformanceCounterProperties', 'SetTimeInNanoSecond'),
        'PcdLib.h': ('PcdGet8', 'PcdGet16', 'PcdGet32', 'PcdGet64', 'PcdGetPtr', 'PcdGetBool', 'PcdSet8',
                     'PcdSet32', 'PcdSet64', 'PcdSetPtr', 'FixedPcdGet8', 'FixedPcdGet32', 'FixedPcdGet64',
                     'FixedPcdGetPtr', 'FixedPcdGetBool', 'PcdGetSize', 'PcdGetNextToken'),
        'DebugLib.h': ('DEBUG', 'ASSERT', 'DebugPrint', 'DebugAssert'),
        'PrintLib.h': ('AsciiSPrint', 'UnicodeSPrint', 'AsciiVSPrint', 'UnicodeVSPrint'),
        'HobLib.h': ('GetHobList', 'GetNextHob', 'GetFirstGuidHob', 'GetNextGuidHob', 'BuildGuidHob',
                     'BuildGuidDataHob', 'BuildResourceDescriptorHob', 'BuildMemoryAllocationHob',
                     'BuildFvHob', 'BuildStackHob', 'BuildCpuHob'),
        'UefiBootServicesTableLib.h': ('gBS', 'gST'),
        'UefiRuntimeServicesTableLib.h': ('gRT',),
        'UefiLib.h': ('Print', 'AsciiPrint', 'GetStringFromHandle'),
        'UefiDriverEntryPoint.h': ('_ModuleEntryPoint',),
        'BaseLib.h': ('AsciiStrLen', 'AsciiStrCmp', 'AsciiSPrint', 'MultU64x32', 'DivU64x32', 'DivU64x64',
                      'MultU64x64', 'LShiftU64', 'RShiftU64', 'GetPowerOfTwo64', 'CpuDeadLoop',
                      'AsciiStrDecimalToUintn', 'UnicodeStrToAsciiStrS', 'AsciiStrCpyS', 'AsciiStrSize',
                      'AsciiStrToUnicodeStrS', 'StrCpyS', 'UnicodeSPrint'),
        'ArmLib.h': ('ArmReadMpidr', 'ArmReadCurrentEL', 'ArmDisableDataCache', 'ArmEnableInstructionCache',
                     'ArmInvalidateInstructionCache', 'ArmWriteHcr', 'ArmEnableVFP', 'ArmDisableCachesAndMmu'),
    }
    CALL = re.compile(r'\b([A-Za-z_][A-Za-z0-9_]*)\s*\(')

    def tu_includes(path, seen=None):
        seen = set() if seen is None else seen
        incs = set()
        base = os.path.dirname(path)
        for line in read(path).splitlines():
            m = re.match(r'\s*#include\s+([<"])([^>"]+)[>"]', line)
            if not m:
                continue
            name = os.path.basename(m.group(2))
            incs.add(name)
            local = os.path.join(base, m.group(2))
            if os.path.isfile(local) and local not in seen:
                seen.add(local)
                incs |= tu_includes(local, seen)
        return incs

    for root in (os.path.join(PLATFORM, 'Silicon'), os.path.join(PLATFORM, 'Platform')):
        for dirpath, dirs, files in os.walk(root):
            for name in files:
                if not name.endswith('.c'):
                    continue
                path = os.path.join(dirpath, name)
                body = read(path)
                incs = tu_includes(path)
                called = set(m.group(1) for m in CALL.finditer(body))
                # gBS->X (...), gST->..., gRT->...: the helper is the table itself
                called |= set(re.findall(r'\b(gBS|gST|gRT)\s*->', body))
                for header, helpers in HELPER_HEADER.items():
                    if header in incs:
                        continue
                    missing = sorted(h for h in helpers if h in called)
                    if missing:
                        problems.append('%s: uses %s but does not include <%s>' % (
                            os.path.relpath(path, PROJ), ', '.join(missing), header))

    WRONG_NAMES = {
        'AsciiDecimalStrToUintn': 'AsciiStrDecimalToUintn',
        'ShiftRight64': 'RShiftU64',
        'ShiftLeft64': 'LShiftU64',
        'UnicodeStrToAsciiS': 'UnicodeStrToAsciiStrS',
        'AsciiStrToUnicodeS': 'AsciiStrToUnicodeStrS',
    }
    for root in (os.path.join(PLATFORM, 'Silicon'), os.path.join(PLATFORM, 'Platform')):
        for dirpath, dirs, files in os.walk(root):
            for name in files:
                if not name.endswith(('.c', '.h')):
                    continue
        path = os.path.join(dirpath, name)
        for wrong, right in WRONG_NAMES.items():
            if re.search(r'\b' + wrong + r'\s*\(', read(path)):
                problems.append('%s: %s does not exist in BaseLib, use %s' % (
                    os.path.relpath(path, PROJ), wrong, right))

    # "implicit declaration of function" is the next thing that only shows up
    # in the real build (16.12.2026, Mt7988UsbDxe: UnicodeStrToAsciiS). Every
    # name called as a function from platform sources must be known from a
    # header of the EDK2 packages in use, from a platform header/source, or be
    # a C keyword. Calls through a pointer (gBS->X, PciIo->Mem.Read) and the
    # field names of C structs are not function names.
    def strip_c(text):
        # keep the line count: callers report line numbers
        text = re.sub(r'/\*.*?\*/', lambda m: re.sub(r'[^\n]', ' ', m.group(0)), text, flags=re.S)
        text = re.sub(r'"(?:\\.|[^"\\])*"', '""', text)
        return re.sub(r'//[^\n]*', '', text)

    # a function definition: type words, name, argument list, then "{" on the
    # same line or later (a prototype ends with ";")
    FUNCDEF = re.compile(r'^\s*(?:[A-Za-z_]\w*[ \t\*]+)+\**([A-Za-z_]\w*)\s*\([^;{}]*?\)\s*\{', re.M)
    CALL_KNOWN_HEADERS = []
    for pkg in ('MdePkg', 'MdeModulePkg', 'ArmPkg', 'EmbeddedPkg', 'UefiCpuPkg', 'ShellPkg'):
        CALL_KNOWN_HEADERS += glob.glob(os.path.join(EDK2, pkg, 'Include', '**', '*.h'), recursive=True)
    for root in (os.path.join(PLATFORM, 'Silicon'), os.path.join(PLATFORM, 'Platform')):
        for dirpath, dirs, files in os.walk(root):
            CALL_KNOWN_HEADERS += [os.path.join(dirpath, f) for f in files if f.endswith(('.h', '.c'))]
    known = set()
    known_h = set()   # names from headers only: a same-file helper defined late is still an implicit declaration
    for hdr in CALL_KNOWN_HEADERS:
        text = strip_c(read(hdr))
        known |= set(re.findall(r'#define\s+([A-Za-z_]\w*)\s*\(', text))
        if hdr.endswith('.h'):
            known_h |= set(re.findall(r'\b([A-Za-z_]\w*)\s*\(', text)) | set(re.findall(r'#define\s+([A-Za-z_]\w*)\s*\(', text))
        if hdr.endswith('.h'):
            # prototypes, function-like macros, and callback typedefs
            known |= set(re.findall(r'\b([A-Za-z_]\w*)\s*\(', text))
        else:
            # platform sources: function definitions only (EDK2 style: the
            # name alone on a line before the argument list), not call sites
            known |= set(re.findall(r'^\s*\*?\s*([A-Za-z_]\w*)\s*\(\s*$', text, re.M))
            # and the classic style (return type and arguments on the line of
            # the name), as in third-party sources
            known |= set(FUNCDEF.findall(text))
            # names of function parameters ("IN FILTER_FUNCTION Filter OPTIONAL,"):
            # a parameter may be called as a function pointer
            known |= set(re.findall(r'^\s*(?:IN|OUT)\s+[\w\s\*]+?\b([A-Za-z_]\w*)\s*(?:OPTIONAL)?\s*,?\s*$', text, re.M))
    KEYWORDS = {'if', 'while', 'for', 'switch', 'return', 'sizeof', 'defined',
                'void', 'VOID', 'BOOLEAN', 'CHAR8', 'CHAR16', 'EFI_STATUS', 'EFI_EVENT', 'EFI_HANDLE'}
    KEYWORDS |= set('UINT8 UINT16 UINT32 UINT64 UINTN INT8 INT16 INT32 INT64 INTN'.split())
    CALLSITE = re.compile(r'(?<![\.\->\w])([A-Za-z_]\w*)\s*\(')
    for root in (os.path.join(PLATFORM, 'Silicon'), os.path.join(PLATFORM, 'Platform')):
        for dirpath, dirs, files in os.walk(root):
            for name in files:
                if not name.endswith('.c'):
                    continue
                path = os.path.join(dirpath, name)
                text = strip_c(read(path))
                # names defined in this file: function definitions and function-like macros
                local = set(re.findall(r'^\s*([A-Za-z_]\w*)\s*\(\s*$', text, re.M))
                local |= set(FUNCDEF.findall(text))
                # function pointer variables (a typedef in capitals names the type)
                local |= set(re.findall(r'^\s*(?:STATIC\s+)?[A-Z][A-Z0-9_]+\s+\**(m\w+)\s*;', text, re.M))
                local |= set(re.findall(r'#define\s+([A-Za-z_]\w*)\s*\(', text, re.M))
                # a function of this file must be declared or defined before
                # its first call, otherwise the build reports an implicit declaration
                first_decl = {}
                for m in re.finditer(r'^\s*\*?\s*([A-Za-z_]\w*)\s*\(\s*$', text, re.M):
                    first_decl.setdefault(m.group(1), m.start())
                for m in CALLSITE.finditer(text):
                    ident = m.group(1)
                    if ident in KEYWORDS:
                        continue
                    macro_pos = {m2.group(1): m2.start() for m2 in re.finditer(r'#define\s+([A-Za-z_]\w*)\s*\(', text)}
                    if ident in first_decl and first_decl[ident] > m.start() and ident not in known_h and \
                            not (ident in macro_pos and macro_pos[ident] < m.start()):
                        line = text.count('\n', 0, m.start()) + 1
                        problems.append('%s:%d: %s is called before it is declared' % (os.path.relpath(path, PROJ), line, ident))
                        continue
                    if ident in local or ident in known:
                        continue
                    line = text.count('\n', 0, m.start()) + 1
                    problems.append('%s:%d: call to unknown function %s' % (os.path.relpath(path, PROJ), line, ident))
    # A .vfr source is compiled into <base>.c (array <base>Bin[]) that the
    # build adds to the module; there is no <base>.h to include (16.12.2026,
    # BpiR4HiiDxe: "BpiR4HiiVfr.h: No such file"). Declare the array extern.
    for root in (os.path.join(PLATFORM, 'Silicon'), os.path.join(PLATFORM, 'Platform')):
        for dirpath, dirs, files in os.walk(root):
            for name in files:
                if not name.endswith('.inf'):
                    continue
                inf = os.path.join(dirpath, name)
                vfrs = [os.path.splitext(v)[0] for v in re.findall(r'^\s+([\w/]+\.vfr)\s*$', read(inf), re.M | re.I)]
                if not vfrs:
                    continue
                for c in [f for f in files if f.endswith('.c')]:
                    src = read(os.path.join(dirpath, c))
                    # the extern may live in a module header
                    src += ''.join(read(os.path.join(dirpath, h)) for h in files if h.endswith('.h'))
                    for v in vfrs:
                        base = os.path.basename(v)
                        if re.search(r'#include\s*"' + re.escape(base) + r'\.h"', src):
                            problems.append('%s: %s.h does not exist, VFR output is compiled as %s.c; '
                                            'use "extern UINT8 %sBin[];"' % (os.path.relpath(os.path.join(dirpath, c), PROJ), base, base, base))
                        if not re.search(r'extern\s+UINT8\s+' + re.escape(base) + r'Bin\s*\[', src) and \
                                re.search(r'\b' + re.escape(base) + r'Bin\b', src):
                            problems.append('%s: %sBin used without an extern declaration' % (
                                os.path.relpath(os.path.join(dirpath, c), PROJ), base))
    # VfrCompile parses the preprocessed VFR with a small grammar: a header
    # with typedefs (Guid/MdeModuleHii.h) makes it choke on every line
    # ("unrecognized input", 16.12.2026). EFI_NON_DEVICE_CLASS and friends
    # are grammar keywords, not macros.
    for root in (os.path.join(PLATFORM, 'Silicon'), os.path.join(PLATFORM, 'Platform')):
        for dirpath, dirs, files in os.walk(root):
            for name in files:
                if not name.endswith('.vfr'):
                    continue
                path = os.path.join(dirpath, name)
                text = read(path)
                if re.search(r'\bclass\s*=\s*EFI_\w+', text):
                    problems.append('%s: class takes VfrCompile keywords (NON_DEVICE, DISK_DEVICE, ...), '
                                    'not EFI_*_CLASS macros' % os.path.relpath(path, PROJ))
                for inc in re.findall(r'#include\s*<([^>]+)>', text):
                    if inc == 'Uefi.h':
                        problems.append('%s: #include <Uefi.h> in a VFR pulls ProcessorBind.h (_Static_assert), '
                                        'VfrCompile fails; use <Uefi/UefiMultiPhase.h>' % os.path.relpath(path, PROJ))
                        continue
                    cand = None
                    for base in (EDK2 + '/MdePkg/Include', EDK2 + '/MdeModulePkg/Include'):
                        if os.path.isfile(os.path.join(base, inc)):
                            cand = os.path.join(base, inc)
                            break
                    text = read(cand) if cand else ''
                    # Uefi/UefiMultiPhase.h hides its typedefs behind VFRCOMPILE, which
                    # the VFR preprocessor defines: it is the sanctioned VFR include.
                    if text and re.search(r'^\s*typedef\b', text, re.M) and 'VFRCOMPILE' not in text:
                        problems.append('%s: <%s> has typedefs, VfrCompile cannot parse it' % (
                            os.path.relpath(path, PROJ), inc))
    check_device_tree(problems)

    uniq = []
    for p in problems:
        if p not in uniq:
            uniq.append(p)
    print('INFs scanned: %d, components: %d' % (len(seen), len(comps)))

    # "-Werror=unused-but-set-variable" / "-Werror=unused-variable" cost a
    # build cycle on the board (16.12.2026, Mt7988UsbDxe). Heuristic on the
    # platform sources: a local variable of a function whose every
    # occurrence is its declaration or the left side of an assignment is
    # never read. Functions end with "}" in column 0 (EDK2 style), locals
    # are declared after the "{" of the function.
    LOCAL_DECL = re.compile(
        r'^\s{2,}(?:CONST\s+)?(?:volatile\s+)?'
        r'(?:UINT8|UINT16|UINT32|UINT64|UINTN|INT8|INT16|INT32|INT64|INTN|BOOLEAN|CHAR8|CHAR16|'
        r'VOID|EFI_STATUS|EFI_EVENT|EFI_HANDLE|EFI_TPL)\s*\*?\s*(\w+)\s*(?:=[^;]*)?;\s*$')
    # "var =", "var |=" ... and a bare "var++;" statement only write; an
    # increment inside an expression ("a[i++]", "*p++") reads the value
    ASSIGN = (r'\b%s\s*(?:\+|-|\*|/|<<|>>|&|\^|\|)?=(?!=)|(?<!\*)(?<!\*\s)\b%s\s*(?:\+\+|--)\s*;'
              r'|(?:\+\+|--)\s*\b%s\b\s*;')

    for root in (os.path.join(PLATFORM, 'Silicon'), os.path.join(PLATFORM, 'Platform')):
        for dirpath, dirs, files in os.walk(root):
            for name in files:
                if not name.endswith('.c'):
                    continue
                path = os.path.join(dirpath, name)
                lines = strip_c(read(path)).splitlines()
                # split into function bodies: from a "{" in column 0 to the next "}" in column 0
                body, inside, lineno = [], False, 0
                bodies = []
                for no, line in enumerate(lines, 1):
                    if line == '{':
                        inside, body, lineno = True, [], no
                        continue
                    if inside and line == '}':
                        bodies.append((lineno, body))
                        inside = False
                        continue
                    if inside:
                        body.append((no, line))
                for start, body in bodies:
                    text = '\n'.join(l for _, l in body)
                    decls = {}
                    for no, line in body:
                        m = LOCAL_DECL.match(line)
                        if m:
                            decls.setdefault(m.group(1), no)
                    for var, no in decls.items():
                        occ = [mm.span() for mm in re.finditer(r'\b%s\b' % re.escape(var), text)]
                        decl = re.search(r'^\s{2,}(?:CONST\s+)?(?:volatile\s+)?\w+\s*\*?\s*%s\s*(?:=[^;]*)?;\s*$'
                                         % re.escape(var), text, re.M)
                        decl_span = decl.span() if decl else (-1, -1)
                        v = re.escape(var)
                        sets = [mm.span() for mm in re.finditer(ASSIGN % (v, v, v), text)]

                        def is_read(span, d=decl_span, s=sets):
                            return not (d[0] <= span[0] < d[1]) and not any(a <= span[0] < b for a, b in s)

                        if not any(is_read(s) for s in occ):
                            problems.append('%s:%d: local variable %r is never read (unused / set but not used)'
                                            % (os.path.relpath(path, PROJ), no, var))

    # Entry point of every INF must be declared as
    #   EFI_STATUS EFIAPI Name (IN EFI_HANDLE ImageHandle, IN EFI_SYSTEM_TABLE *SystemTable)
    # A lost '*' in the second parameter only shows up at link time as
    # "conflicting types" (15.12.2026, BpiR4Dxe).
    for root in (os.path.join(PLATFORM, 'Silicon'), os.path.join(PLATFORM, 'Platform')):
        for dirpath, dirs, files in os.walk(root):
            for name in files:
                if not name.endswith('.inf'):
                    continue
                inf = os.path.join(dirpath, name)
                m = re.search(r'^\s*ENTRY_POINT\s*=\s*(\w+)', read(inf), re.M)
                if not m:
                    continue
                ep = m.group(1)
                srcs = [os.path.join(dirpath, s) for s in
                        re.findall(r'^\s+([\w/]+\.(?:c|S))\s*$', read(inf), re.M)]
                pat = re.compile(ep + r'\s*\((?:[^)]*?)EFI_SYSTEM_TABLE\s*(\*?)\s*\w+\s*\)', re.S)
                found = None
                for s in srcs:
                    fm = pat.search(read(s))
                    if fm:
                        found = fm
                        break
                if found is None:
                    problems.append('%s: entry point %s not found in sources' % (
                        os.path.relpath(inf, PROJ), ep))
                elif found.group(1) != '*':
                    problems.append('%s: entry point %s: EFI_SYSTEM_TABLE parameter is missing the "*"'
                                     % (os.path.relpath(inf, PROJ), ep))
    for p in problems[len(uniq):]:
        if p not in uniq:
            uniq.append(p)
    for p in uniq:
        print(p)
    print('problems: %d' % len(uniq))
    return 1 if uniq else 0


if __name__ == '__main__':
    sys.exit(main())
