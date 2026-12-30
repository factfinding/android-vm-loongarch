#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Make the archive for the users from the directory that bundle.py made on LoongArch.

    package.py BUNDLE OUT

It is unpacked anywhere and runs on every distribution. Needs only Python and xz.
"""
import io
import os
import re
import subprocess
import sys
import tarfile
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
NAME = 'android-vm'
TESTS = ('android_drive',)


def main(bundle, out):
    with open(ROOT + '/CMakeLists.txt') as f:
        version = re.search(r'^project\(.* VERSION ([\d.]+)', f.read(), re.M).group(1)
    # Unpacked without the version: the program replaces itself there with new versions.
    top = NAME
    path = f'{out}/{NAME}-{version}-{os.uname().machine}.tar'
    mtime = int(os.environ.get('SOURCE_DATE_EPOCH', time.time()))
    os.makedirs(out, exist_ok=True)
    with tarfile.open(path, 'w', format=tarfile.PAX_FORMAT) as tar:
        def entry(name, kind, mode, data=b'', link=''):
            t = tarfile.TarInfo(f'{top}/{name}' if name else top)
            t.type, t.mode, t.size, t.linkname, t.mtime = kind, mode, len(data), link, mtime
            tar.addfile(t, io.BytesIO(data))

        def file(name, source):
            with open(source, 'rb') as f:
                entry(name, tarfile.REGTYPE, 0o755 if os.access(source, os.X_OK) else 0o644, f.read())

        entry('', tarfile.DIRTYPE, 0o755)
        # What the user starts
        entry(NAME, tarfile.SYMTYPE, 0o777, link='bin/avm')
        file('使用说明.txt', ROOT + '/packaging/readme.txt')
        file('LICENSE', ROOT + '/LICENSE')
        for directory, names, files in os.walk(bundle):
            names.sort()
            place = os.path.relpath(directory, bundle)
            if place != '.':
                entry(place, tarfile.DIRTYPE, 0o755)
            for f in sorted(files):
                if f not in TESTS:
                    file(os.path.normpath(f'{place}/{f}'), os.path.join(directory, f))
        file('share/licenses/README.txt', ROOT + '/packaging/licenses.txt')
    subprocess.run(['xz', '-T0', '-9', '-f', path], check=True)
    print(f'{path}.xz: {os.path.getsize(path + ".xz") / 1e6:.1f} MB')


if __name__ == '__main__':
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(*sys.argv[1:])
