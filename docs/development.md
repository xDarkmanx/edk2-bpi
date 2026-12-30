# How the project works, and development

English | [Русская версия](development_ru.md)

## How the firmware is built

The project is a layer on top of two upstream trees. The repository holds only the
EDK2 platform (`sources/edk2-platforms/`, laid out like tianocore's edk2-platforms), patches
and scripts; the TF-A and EDK2 sources are downloaded at fixed commits.

```
configs/<comp>-source.conf   REPO, BRANCH, COMMIT — what to download
scripts/fetch.sh             fetches exactly COMMIT (git init + fetch --depth 1 <sha>)
sources/atf, sources/edk2-core working trees (not in the project's git, re-created by fetch)
sources/edk2-platforms       our platform (in the project's git; the only thing under sources/ that must not be deleted)
patches/<comp>/series        the patch list, applied with patch -p1 from the tree root
scripts/build-atf.sh         TF-A: make PLAT=mt7988 BOOT_DEVICE=sdmmc DRAM_USE_DDR4=1 ... → BL2 + FIP
scripts/build-edk2.sh        EDK2: BaseTools + build -p Platform/BananaPi/BPI-R4/BPI_R4.dsc → BL33_AP_UEFI.Fv
scripts/create-sd-image.sh   GPT image with bl2/bl2-snand/fip (the OS partitions are made by the installer)
```

The core tree is called `edk2-core`, not `edk2`: EDK2 matches paths against WORKSPACE by a plain
string prefix, so a sibling `edk2-platforms` would be taken for a directory inside `edk2`. The build
refuses such prefixes (`scripts/build-edk2.sh`).

Compilation runs in a Docker container (`Dockerfile`: Debian trixie, `gcc-aarch64-linux-gnu`,
device-tree-compiler, u-boot-tools (mkimage), parted/gdisk, …) so that the result does not
depend on the host. Fetching the sources and the patches work on the host.

What depends on what:

- BL2 (TF-A) reads the FIP from the SD at the offset of the `fip` partition, loads BL31 into TZRAM and
  BL33 at `0x41e00000` (the same value EDK2 considers its `PcdFdBaseAddress`).
- EDK2 is built as BL33: SEC → PrePi (the platform's PrePiLib brings up UART, memory, MMU, prepares
  the HOBs) → DXE → BDS. All SoC drivers are ours, in `sources/edk2-platforms/`.
- The FIP is assembled by TF-A from `BL33=uefi-bl33.Fv` (a copy of `output/edk2/BL33_AP_UEFI.Fv`).

## Source pins

The versions are fixed in `configs/atf-source.conf` and `configs/edk2-source.conf`. A tree never
follows a branch: `make fetch-all` brings it exactly to `COMMIT`.

To update a version:

```bash
# 1. The new commit in configs/<comp>-source.conf
make <comp>-fetch               # the tree switches
make <comp>-clean               # drop the old patches and the build
make <comp>-patches-apply       # a patch does not apply — fix it (see below)
make uefi-image                 # verify on the board
```

TF-A comes from Frank Wunderlich's tree (`frank-w/u-boot`, branches `mtk-atf-*`):
upstream TF-A plus the MediaTek APSOC platform patches (BL2 with DRAM, boot drivers).
The build does not use its `build.sh`, it calls `make` with explicit flags:

| Flag | Meaning |
|---|---|
| `PLAT=mt7988` | the SoC |
| `BOOT_DEVICE=sdmmc` | where BL2 looks for the FIP (also `spim-nand`, `emmc`, `nor` — not debugged in this project) |
| `DRAM_USE_DDR4=1` | a board with DDR4 (not DDR3) |
| `DRAM_USE_COMB=1` | combined DRAM module (detects the chips itself, instead of separate modules per size) |
| `DDR4_4BG_MODE=1` | 8 GiB (4-bank-group chips); `RAM=4g` removes the flag |
| `USE_MKIMAGE=1`, `MKIMAGE=/usr/bin/mkimage` | BL2 in the format the BootROM accepts |
| `BUILD_STRING=…` | the string after the version in `NOTICE: BL2: v2.14.0(release):…` |

## Patches

A patch is a plain `git diff` (or `diff -u`) against the clean tree at the pinned commit.
The files live in `patches/<comp>/`, the order and the set come from `series`
(one file name per line, `#` is a comment). Application is idempotent:
`make <comp>-patches-apply` can be run again, already applied patches are skipped.

### Making a new patch

```bash
make atf-clean                         # clean tree at COMMIT (the same for edk2)
make atf-patches-apply                 # applied: everything already in series
cd sources/atf && <edit> && git diff > ../../patches/atf/1002-short-name.patch
```

Then add the file name to `patches/atf/series` and verify from a clean tree:

```bash
make atf-patches-apply-safe && make atf-info
```

Patch requirements:

- A git-style header: `Subject: [PATCH 1/1] <package>: <what was done>` and the text of
  **why** (what is observed on the board without the patch), then `Signed-off-by: Name <email>`.
  The EDK2 patches are formatted so that they can be sent to tianocore as is.
- One patch — one logical change; numbering `NNNN-<package>-<point>.patch`.
- Changes to EDK2: upstream files are CRLF. Added lines (`+`) must stay CRLF — `git diff` from
  inside the tree keeps the bytes as they are; do not "normalise" the patch with an editor.
  After editing a patch by hand check the line counts in the hunk headers (`@@ -a,b +c,d @@`) —
  `patch` refuses a hunk when the counts do not match.

### What is in the patches now

`patches/atf/1001-bl33-16mb-size-limit.patch` — BL2 limits BL33 to two mebibytes
(`image_max_size = 0x200000`), EDK2 does not fit. The limit is raised to 16 MiB (about 18 MiB is
free there up to ramoops/TZRAM), the FIP decompression buffer — from 4 to 8 MiB (up to the block I/O
buffer `0x41000000`, more is impossible). A FIP with BL33 > 2 MiB boots only with this BL2. The
numbers (`0x41e00000`, `0x40800000`, `0x41000000`) come from
`plat/mediatek/apsoc_common/bl2/bl2_plat_setup.*` of the TF-A tree.

`patches/edk2/` — listed in the README. The platform counts on the patched tree: for example,
`FrontPageCustomizeLib` (a library class from patch 0001) is needed by `BpiR4FrontPageLib`;
the build does not pass on a clean EDK2.

## The EDK2 platform (`sources/edk2-platforms/`)

The layout repeats edk2-platforms: packages `Silicon/<vendor>/<SoC>` and `Platform/<board>`.

| Directory | Contents |
|---|---|
| `Silicon/MediaTek/MT7988/MT7988.dec` | SoC PCDs: block addresses, clocks, `PcdDeviceTreeName` |
| `Silicon/MediaTek/MT7988/Library/` | `PlatformLib` (PrePi: memory, UART, MMU), `MemoryInitPeiLib`, `ResetSystemLib` (PSCI), `Mt7988I2cLib`, `Mt7988GpioLib`, `TlvEepromLib` |
| `Silicon/MediaTek/MT7988/Drivers/` | `MsdcDxe` (SD), `Mt7988UsbDxe` (xHCI), `FdtPlatformDxe` (DTB and overlays), `SnfiNandDxe` (the UEFI variables in the SPI NAND, the flash protocol), `NandUpdateDxe` (the `nandupdate` shell command) |
| `Silicon/MediaTek/MT7988/MT7988.fdf` | composition of the FVs: DXE FV, compact FV, apriori |
| `Silicon/MediaTek/MediaTek.dsc.inc` | the shared part of the DSC: libraries, PCDs, core modules (MdeModulePkg) |
| `Silicon/MediaTek/Library/` | `PlatformBootManagerLib` (keys, banner, boot order), `PlatformHookLib` |
| `Platform/BananaPi/BPI-R4/BPI_R4.dsc` | the board DSC: includes `MediaTek.dsc.inc`, board libraries, `FvMainModules` |
| `Platform/BananaPi/BPI-R4/Library/` | `BpiR4FrontPageLib` (Front Page banner from SMBIOS/EEPROM) |
| `Platform/BananaPi/BPI-R4/Drivers/` | `BpiR4Dxe` (ID EEPROM over I2C, SMBIOS, board id protocol), `BpiR4HiiDxe` (the "ID EEPROM" form), `BpiR4BoardOptionsDxe` (the "Board Options" form: storage, second port, Wi-Fi — the overlay list `FdtPlatformDxe` applies) |
| `Platform/BananaPi/BPI-R4/DeviceTree/` | the device tree the firmware publishes: `devicetree/` and `include/` are the dtsi files and dt-bindings headers of the vanilla kernel (`tools/sync-dts.py`, `make dts-sync`; the pin in `configs/dts-source.conf`), `bpi-r4.dts` is the board DTS of the firmware, `overlays/` the overlays "Board Options" selects from; the EDK2 DTC compiles them into RAW files of the FV |

Code rules:

- comments and identifiers in English; EDK2 style (indent 2, `IN/OUT/OPTIONAL`, the function
  name on its own line); every file with `/** @file … */`, `Copyright` and
  `SPDX-License-Identifier: BSD-2-Clause-Patent`;
- the TF-A style macros `BIT(n)`, `U(x)`, `GENMASK` do not exist in EDK2 — use `BITn`, `SIZE_…`, `BASE_…`;
- EFI protocols: `UsbIo->UsbControlTransfer(This, Request, Direction, Timeout, Data,
  DataLength /*by value*/, &Status)` — seven arguments;
- a `VOID*` PCD holding a GUID is 16 bytes in memory (Data1–Data3 in LE), not a struct initialiser;
- VFR: `<Uefi/UefiMultiPhase.h>` instead of `<Uefi.h>`; `class` takes VfrCompile keywords
  (`DISK_DEVICE`, `NON_DEVICE`…), not `EFI_*_CLASS`; the VFR output is `<name>.c` with the array
  `<name>Bin[]`, which needs `extern UINT8 <name>Bin[];`.

### Static check without a build

```bash
make edk2-fetch && make edk2-patches-apply    # once
make preflight
```

`tools/preflight.py` walks the platform DSC/FDF and checks: whether the library classes and INFs
resolve, whether the PCDs/GUIDs/protocols are declared in the module's packages, whether every DSC
component got into an FV, and for TF-A macros, calls to undeclared functions, unused variables,
typical VFR mistakes and entry points. The expected result is `problems: 0`.
The check was written from mistakes that previously surfaced only on the board, and saves the
"build → flash → UART" cycle.

## Debugging on the board

- Build `EDK2_BUILD=DEBUG`: the SEC/DXE log goes to UART (`DEBUG ((DEBUG_INFO, …))`).
  `RELEASE` — silent, Front Page only.
- Log to a file from the very start — it is easier to find where it stopped:
  `stty -F /dev/ttyACM0 115200 raw -echo; cat /dev/ttyACM0 | tee serial.log &`.
- Silence after `BL31: …` — EDK2 fell before the UART was initialised (PrePi), or BL2 did not load
  BL33 (wrong FIP size/address). `dmem` in the Shell, `devtree`, `dh -p …`.
- To see what Linux sees on the same hardware, the netrix kernel over SSH is handy:
  USB topology (`lsusb -t`), DTS (`/proc/device-tree`), registers (`devmem`).

## License and contributions

The project code is BSD-2-Clause-Patent (like EDK2/TF-A). New files — with this SPDX.
What is carried over from the Linux kernel (the DTS) stays under `GPL-2.0-only OR MIT`, MIT is used.
From Linux/U-Boot (GPL) only the knowledge of registers and algorithms is carried into the
platform, in our own words; a verbatim transfer of code would make the file GPL.
