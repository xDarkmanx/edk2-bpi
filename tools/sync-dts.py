#!/usr/bin/env python3
"""Copy the device tree sources the firmware publishes from the vanilla kernel.

The firmware compiles the board device tree from the dtsi files of the kernel
pinned in configs/dts-source.conf, unchanged, and adds what is its own on top:
the board DTS and the overlays under DeviceTree/. The files are read with
"git show" from the kernel clone, so the clone may have any branch checked out.

Target: sources/edk2-platforms/Platform/BananaPi/BPI-R4/DeviceTree/
  devicetree/  arch/arm64/boot/dts/mediatek/<board>.dtsi and the dtsi files it includes
  include/     include/dt-bindings/** headers these files use

Usage: python3 tools/sync-dts.py [--check] [--kernel DIR] [board.dtsi]
  --check      compare the target with the kernel and exit with 1 on a difference, copy nothing
  --kernel DIR kernel clone (default sources/linux)
The board defaults to mt7988a-bananapi-bpi-r4.dtsi.
"""
import argparse
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TARGET = os.path.join(ROOT, 'sources', 'edk2-platforms', 'Platform', 'BananaPi', 'BPI-R4', 'DeviceTree')
CONF = os.path.join(ROOT, 'configs', 'dts-source.conf')
DTS_DIR = 'arch/arm64/boot/dts/mediatek'
INC_DIR = 'include'

INC_RE = re.compile(r'^\s*#include\s*[<"]([^>"]+)[>"]', re.M)


def die(msg):
    sys.exit('sync-dts: ' + msg)


def read_conf(path):
    with open(path, encoding='utf-8') as f:
        conf = dict(re.findall(r'^\s*DTS_(\w+)\s*=\s*"([^"]*)"', f.read(), re.M))
    for key in ('REPO', 'COMMIT'):
        if key not in conf:
            die('%s has no DTS_%s' % (path, key))
    return conf


class Kernel:
    """The files of one commit of a kernel clone, read with git show."""

    def __init__(self, tree, commit):
        r = subprocess.run(['git', '-C', tree, 'cat-file', '-e', '%s^{commit}' % commit],
                           capture_output=True, text=True)
        if r.returncode != 0:
            die(('clone %s at %s first (%s)' % (conf['REPO'], commit, tree)) if not os.path.isdir(tree)
                else '%s has no commit %s' % (tree, commit))
        self.tree, self.commit, self.cache = tree, commit, {}

    def read(self, path):
        """Text of a file at the commit, None when there is no such file."""
        if path not in self.cache:
            r = subprocess.run(['git', '-C', self.tree, 'show', '%s:%s' % (self.commit, path)],
                               capture_output=True)
            self.cache[path] = r.stdout.decode('utf-8') if r.returncode == 0 else None
        return self.cache[path]


def sources(kernel, board):
    """{path: text} of the board dtsi, the dtsi files and the dt-bindings headers it includes."""
    files = {}
    todo = [DTS_DIR + '/' + board]
    while todo:
        path = todo.pop()
        if path in files:
            continue
        text = kernel.read(path)
        if text is None:
            die('missing in the kernel: ' + path)
        files[path] = text
        for name in INC_RE.findall(text):
            if name.endswith('.dtsi') or name.endswith('.dts'):
                found = os.path.normpath(os.path.join(os.path.dirname(path), name))
            else:
                # a header: next to the including file, then under include/
                found = None
                for cand in (os.path.normpath(os.path.join(os.path.dirname(path), name)), INC_DIR + '/' + name):
                    if kernel.read(cand) is not None:
                        found = cand
                        break
                if found is None:
                    die('missing header %s (included by %s)' % (name, path))
                if not found.startswith(INC_DIR + '/dt-bindings/'):
                    die('header outside include/dt-bindings: ' + found)
            todo.append(found)
    return files


def target_path(path):
    """Where a kernel file lives in the platform."""
    if path.startswith(INC_DIR + '/'):
        return os.path.join('include', path[len(INC_DIR) + 1:])
    return os.path.join('devicetree', os.path.basename(path))


def expected_files():
    """Files of the target directory now, relative to it."""
    found = set()
    for sub in ('devicetree', 'include'):
        for dirpath, dirs, files in os.walk(os.path.join(TARGET, sub)):
            for name in files:
                found.add(os.path.relpath(os.path.join(dirpath, name), TARGET))
    return found


def main():
    global conf
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--check', action='store_true', help='compare with the kernel, copy nothing')
    ap.add_argument('--kernel', default=os.path.join(ROOT, 'sources', 'linux'), help='kernel clone')
    ap.add_argument('board', nargs='?', default='mt7988a-bananapi-bpi-r4.dtsi')
    args = ap.parse_args()

    conf = read_conf(CONF)
    kernel = Kernel(args.kernel, conf['COMMIT'])
    files = sources(kernel, args.board)
    want = {target_path(p): text for p, text in files.items()}
    have = expected_files()

    # bytes as the kernel has them: LF, no trailing newline games
    want = {rel: text.encode('utf-8') for rel, text in want.items()}

    differs = sorted(rel for rel in want
                     if rel not in have or open(os.path.join(TARGET, rel), 'rb').read() != want[rel])
    extra = sorted(have - set(want))
    if extra and not args.check:
        for rel in extra:
            os.remove(os.path.join(TARGET, rel))
    elif extra and args.check:
        pass

    if args.check:
        for rel in differs:
            print('differs or missing: %s' % rel)
        for rel in extra:
            print('not from the kernel: %s' % rel)
        if differs or extra:
            sys.exit(1)
        print('sync-dts: %d files match %s (%s)' % (len(want), conf['COMMIT'][:12], conf['BRANCH']))
        return

    for rel in differs:
        path = os.path.join(TARGET, rel)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, 'wb') as f:
            f.write(want[rel])
        print('  %s' % rel)
    print('sync-dts: %d of %d files copied from %s (%s), %d removed'
          % (len(differs), len(want), conf['COMMIT'][:12], conf['BRANCH'], len(extra)))


if __name__ == '__main__':
    main()
