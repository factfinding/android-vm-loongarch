#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Make a directory that runs on any Linux with glibc 2.38 or newer: the program, its Qt and its QEMU.

    bundle.py BUILD OUT [TEST...]     (in the container, see dev.sh bundle)

TESTs are further programs to put beside it, to run them where the bundle runs.

Libraries of the graphics driver, of the C and C++ runtime and of the desktop stay the host's. Two copies of those
in one process do not work, and the driver needs the newest ones.
"""
import os
import re
import shutil
import subprocess
import sys

QT = '/usr/lib64/qt6'
PLUGINS = [
    'platforms/libqxcb.so', 'platforms/libqwayland-generic.so', 'platforms/libqwayland-egl.so',
    'platforms/libqoffscreen.so',
    'xcbglintegrations/libqxcb-egl-integration.so', 'xcbglintegrations/libqxcb-glx-integration.so',
    'wayland-shell-integration', 'wayland-graphics-integration-client', 'wayland-decoration-client',
    'platforminputcontexts', 'platformthemes/libqxdgdesktopportal.so', 'tls', 'imageformats/libqjpeg.so',
]
QML = [
    'QtQml', 'QtQuick/qmldir', 'QtQuick/libqtquick2plugin.so', 'QtQuick/plugins.qmltypes', 'QtQuick/Window',
    'QtQuick/Layouts', 'QtQuick/Templates', 'QtQuick/Dialogs', 'QtQuick/Effects',
    'QtQuick/Controls/qmldir', 'QtQuick/Controls/libqtquickcontrols2plugin.so', 'QtQuick/Controls/Basic',
    'QtQuick/Controls/impl', 'Qt/labs/folderlistmodel',
]
# Beginnings of names
HOST = [
    'ld-linux', 'libc.so', 'libm.so', 'libdl.so', 'libpthread.so', 'librt.so', 'libresolv.so', 'libutil.so',
    'libmvec.so', 'libanl.so', 'libstdc++.so', 'libgcc_s.so', 'libatomic.so',
    'libGL.so', 'libEGL.so', 'libGLX.so', 'libGLESv2.so', 'libOpenGL.so', 'libGLdispatch.so', 'libgbm.so',
    'libdrm', 'libvulkan.so',
    'libX11.so', 'libX11-xcb.so', 'libXext.so', 'libXau.so', 'libXdmcp.so', 'libxcb.so', 'libxcb-dri2.so',
    'libxcb-dri3.so', 'libxcb-glx.so', 'libxcb-present.so', 'libxcb-sync.so', 'libxcb-xfixes.so', 'libxcb-randr.so',
    'libxcb-shm.so', 'libxshmfence.so', 'libwayland-', 'libxkbcommon', 'libSM.so', 'libICE.so', 'libffi.so',
    'libfontconfig.so', 'libfreetype.so', 'libexpat.so', 'libz.so', 'libuuid.so',
    'libglib-2.0.so', 'libgobject-2.0.so', 'libgio-2.0.so', 'libgmodule-2.0.so', 'libgthread-2.0.so',
    'libdbus-1.so', 'libsystemd.so', 'libmount.so', 'libblkid.so', 'libpcre2-8.so',
    'libpulse', 'libasound.so',
]
QEMU_FILES = {
    'x86_64': ['bios-256k.bin', 'kvmvapic.bin', 'linuxboot_dma.bin', 'vgabios-virtio.bin', 'efi-virtio.rom'],
    'loongarch64': ['efi-virtio.rom'],
}
MAX_GLIBC = (2, 38)


def run(*command):
    return subprocess.run(command, check=True, capture_output=True, text=True).stdout


def is_elf(path):
    with open(path, 'rb') as f:
        return f.read(4) == b'\x7fELF'


def of_host(name):
    return any(name.startswith(h) for h in HOST)


def copy(source, target):
    os.makedirs(os.path.dirname(target), exist_ok=True)
    if os.path.isdir(source):
        shutil.copytree(source, target, dirs_exist_ok=True)
    else:
        shutil.copy2(source, target)


def licenses(out, files, qemu):
    """The licenses of what others wrote: a list, and the texts that their packages have."""
    target = out + '/share/licenses'
    if os.path.isdir(qemu + '/share/licenses'):
        copy(qemu + '/share/licenses', target)  # QEMU and virglrenderer, put there when they were built
    os.makedirs(target, exist_ok=True)
    lines = set()
    for path in files:
        q = subprocess.run(['rpm', '-qf', '--qf', '%{NAME}\t%{VERSION}\t%{LICENSE}\n', path], capture_output=True, text=True)
        if q.returncode == 0:
            lines.add(q.stdout)
    for line in lines:
        name = line.split('\t')[0]
        for text in run('rpm', '-qL', name).splitlines():
            if os.path.isfile(text):
                copy(text, f'{target}/{name}/{os.path.basename(text)}')
    with open(target + '/LIST.txt', 'w') as f:
        f.write('Packages of openEuler 24.03 LTS whose libraries are here. Their sources:\n'
                'https://repo.openeuler.org/openEuler-24.03-LTS-SP4/source/ and .../update/source/\n\n' + ''.join(sorted(lines)))


def main(build, out, *tests):
    arch = os.uname().machine
    if os.path.exists(out):
        shutil.rmtree(out)
    for program in (build + '/src/app/avm', *tests):
        copy(program, f'{out}/bin/{os.path.basename(program)}')
    qemu = os.path.dirname(os.path.dirname(os.path.realpath(shutil.which('qemu-system-' + arch))))
    for name in ('qemu-system-' + arch, 'qemu-img'):
        copy(f'{qemu}/bin/{name}', f'{out}/bin/{name}')
    for name in QEMU_FILES[arch]:
        copy(f'{qemu}/share/qemu/{name}', f'{out}/share/qemu/{name}')
    # Vulkan over Venus runs in a process of its own. The QEMU for the tests has none.
    if os.path.exists(f'{qemu}/libexec/virgl_render_server'):
        copy(f'{qemu}/libexec/virgl_render_server', f'{out}/libexec/virgl_render_server')
    for p in PLUGINS:
        copy(f'{QT}/plugins/{p}', f'{out}/plugins/{p}')
    for q in QML:
        copy(f'{QT}/qml/{q}', f'{out}/qml/{q}')
    for directory, _, files in os.walk(out + '/qml'):
        for f in files:
            if f.endswith(('.qmltypes', '.qmlc')):
                os.remove(os.path.join(directory, f))
    with open(out + '/bin/qt.conf', 'w') as f:
        f.write('[Paths]\nPrefix=..\nPlugins=plugins\nQmlImports=qml\n')

    # The libraries of everything, and theirs: ldd follows them all.
    elves = [os.path.join(d, f) for d, _, files in os.walk(out) for f in files if is_elf(os.path.join(d, f))]
    libraries, used = {}, set()
    for e in elves:
        for line in run('ldd', e).splitlines():
            m = re.match(r'\s*(\S+) => (\S+)', line)
            if not m:
                continue
            name, path = m.groups()
            if path == 'not':
                sys.exit(f'{e} needs {name}, which is not here')
            if of_host(name):
                used.add(name)
            else:
                libraries[name] = path
    for name, path in sorted(libraries.items()):
        copy(os.path.realpath(path), f'{out}/lib/{name}')
        elves.append(f'{out}/lib/{name}')
    licenses(out, {os.path.realpath(p) for p in libraries.values()} | {f'{QT}/plugins/{p}' for p in PLUGINS}
             | {f'{QT}/qml/{q}' for q in QML}, qemu)

    newest = {}
    for e in elves:
        os.chmod(e, 0o755)
        subprocess.run(['strip', '--strip-unneeded', e], check=True)
        where = os.path.relpath(out + '/lib', os.path.dirname(e))
        run('patchelf', '--set-rpath', '$ORIGIN' if where == '.' else '$ORIGIN/' + where, e)
        for family, version in re.findall(r'\((GLIBC|GLIBCXX)_([\d.]+)\)', run('objdump', '-T', e)):
            v = tuple(int(x) for x in version.split('.'))
            if v > newest.get(family, ((0,), ''))[0]:
                newest[family] = (v, os.path.relpath(e, out))
    for family, (v, e) in newest.items():
        print(f'needs {family} {".".join(map(str, v))} ({e})')
    if newest['GLIBC'][0] > MAX_GLIBC:
        sys.exit('that is too new')
    print(f'{len(libraries)} libraries inside; from the host: {" ".join(sorted(used))}')
    print('unpacked', run('du', '-sh', out).split()[0])


if __name__ == '__main__':
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    main(*(os.path.abspath(a) for a in sys.argv[1:]))
