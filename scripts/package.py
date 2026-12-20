#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Make the packages from the directory that bundle.py made on LoongArch: one for AOSC OS, one for Debian and deepin.

    package.py BUNDLE OUT

Both hold the same files. The systems have different names for the processor and for the packages with the libraries
that stay the host's (HOST in bundle.py). Needs only Python and xz, so that it also runs where dpkg is not.
"""
import io
import os
import re
import subprocess
import sys
import tarfile
import tempfile
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
NAME = 'android-vm'
HOMEPAGE = 'https://github.com/factfinding/android-vm-loongarch'
HOME = f'usr/lib/{NAME}'
SYSTEMS = {
    'aosc': ('loongarch64',
             'glibc (>= 1:2.38), gcc-runtime, libglvnd, mesa, libdrm, wayland, libxkbcommon, x11-lib, libxcb, fontconfig, '
             'freetype, glib, dbus, systemd, pulseaudio, alsa-lib, zlib, libffi, expat, util-linux-runtime',
             'noto-cjk-fonts, polkit, acl'),
    'debian': ('loong64',
               'libc6 (>= 2.38), libstdc++6 (>= 12), libgcc-s1, libgl1, libglx0, libegl1, libopengl0, libgbm1, libdrm2, '
               'libdrm-amdgpu1, libwayland-client0, libwayland-cursor0, libwayland-egl1, libwayland-server0, libxkbcommon0, '
               'libxkbcommon-x11-0, libx11-6, libx11-xcb1, libxext6, libxcb1, libxcb-glx0, libxcb-randr0, libxcb-shm0, '
               'libxcb-sync1, libxcb-xfixes0, libsm6, libice6, libfontconfig1, libfreetype6, '
               'libglib2.0-0t64 | libglib2.0-0, libdbus-1-3, libsystemd0, libpulse0, libasound2t64 | libasound2, zlib1g, '
               'libuuid1, libexpat1, libffi8',
               'fonts-noto-cjk, pkexec | policykit-1, acl'),
}


class Tar:
    """A tar file with everything owned by root and the permissions made here, not those of the working directory."""

    def __init__(self, path, mtime):
        self.tar, self.mtime, self.directories = tarfile.open(path, 'w', format=tarfile.GNU_FORMAT), mtime, {''}

    def entry(self, name, kind, mode, size=0, data=None, link=''):
        parent = os.path.dirname(name)
        if parent not in self.directories:
            self.entry(parent, tarfile.DIRTYPE, 0o755)
        if kind == tarfile.DIRTYPE:
            self.directories.add(name)
        t = tarfile.TarInfo('./' + name)
        t.type, t.mode, t.size, t.linkname, t.mtime, t.uname, t.gname = kind, mode, size, link, self.mtime, 'root', 'root'
        self.tar.addfile(t, data)

    def text(self, name, text, mode=0o644):
        data = text.encode()
        self.entry(name, tarfile.REGTYPE, mode, len(data), io.BytesIO(data))

    def file(self, name, path, mode=None):
        with open(path, 'rb') as f:
            self.entry(name, tarfile.REGTYPE, mode or (0o755 if os.access(path, os.X_OK) else 0o644), os.path.getsize(path), f)

    def link(self, name, target):
        self.entry(name, tarfile.SYMTYPE, 0o777, link=target)

    def finish(self):
        path = self.tar.name
        self.tar.close()
        subprocess.run(['xz', '-T0', '-9', '-f', path], check=True)
        return path + '.xz'


def ar(out, members, mtime):
    with open(out, 'wb') as o:
        o.write(b'!<arch>\n')
        for name, data in members:
            o.write(f'{name:<16}{mtime:<12}{0:<6}{0:<6}{0o100644:<8o}{len(data):<10}`\n'.encode())
            o.write(data + b'\n' * (len(data) % 2))


def main(bundle, out):
    with open(ROOT + '/CMakeLists.txt') as f:
        version = re.search(r'^project\(.* VERSION ([\d.]+)', f.read(), re.M).group(1)
    mtime = int(os.environ.get('SOURCE_DATE_EPOCH', time.time()))
    packaging = ROOT + '/packaging/'
    os.makedirs(out, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=out) as temp:
        data, size = Tar(temp + '/data.tar', mtime), 0
        for directory, names, files in os.walk(bundle):
            names.sort()
            for f in sorted(files):
                path = os.path.join(directory, f)
                if f == 'android_drive':  # a test
                    continue
                data.file(f'{HOME}/{os.path.relpath(path, bundle)}', path)
                size += os.path.getsize(path)
        data.link(f'usr/bin/{NAME}', f'../lib/{NAME}/bin/avm')
        data.file(f'usr/share/applications/{NAME}.desktop', packaging + f'{NAME}.desktop', 0o644)
        data.file(f'usr/share/icons/hicolor/scalable/apps/{NAME}.svg', ROOT + '/src/app/icons/app.svg', 0o644)
        data.file(f'usr/lib/udev/rules.d/70-{NAME}.rules', packaging + f'70-{NAME}.rules', 0o644)
        data.file(f'usr/share/doc/{NAME}/copyright', packaging + 'copyright', 0o644)
        with open(data.finish(), 'rb') as f:
            data = f.read()
        for system, (arch, depends, recommends) in SYSTEMS.items():
            control = Tar(f'{temp}/{system}.tar', mtime)
            control.text('control', f'Package: {NAME}\nVersion: {version}\nArchitecture: {arch}\n'
                         f'Maintainer: factfinding <factfinding@users.noreply.github.com>\nHomepage: {HOMEPAGE}\nInstalled-Size: {size // 1024}\n'
                         f'Depends: {depends}\nRecommends: {recommends}\nSection: misc\nPriority: optional\n'
                         'Description: Android in a virtual machine with its own kernel\n'
                         ' Runs Android applications and games in a window. It brings its own QEMU and needs\n'
                         ' a LoongArch computer with virtualization (LVZ). Android itself is not in the package.\n')
            for script in ('postinst', 'postrm'):
                control.file(script, packaging + script, 0o755)
            with open(control.finish(), 'rb') as f:
                control = f.read()
            path = f'{out}/{NAME}_{version}_{arch}.deb'
            ar(path, [('debian-binary', b'2.0\n'), ('control.tar.xz', control), ('data.tar.xz', data)], mtime)
            print(f'{path}: {os.path.getsize(path) / 1e6:.1f} MB for {system}')


if __name__ == '__main__':
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(*sys.argv[1:])
