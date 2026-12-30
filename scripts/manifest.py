#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Write the manifest of an Android image, which the program reads from kManifestUrl (src/core/appinfo.h).

    manifest.py VERSION DIRECTORY URL [--program VERSION PACKAGE URL]... [NOTES] > manifest.json

DIRECTORY holds system-VERSION.img, vendor-VERSION.img, ramdisk-VERSION.img and vmlinux-VERSION.efi, and URL is the
directory on the server that gets them. The version is in the names, so that a download that is under way does not
get another file when a new image comes out. The addresses are complete, because GitHub redirects the manifest.

--program names the newest program: PACKAGE is its archive from package.py (android-vm-VERSION-ARCH.tar.xz), URL
where it is downloaded. The program updates itself from it; older programs do not read it.
"""
import hashlib
import json
import os
import re
import sys

FILES = ('system.img', 'vendor.img', 'ramdisk.img', 'vmlinux.efi')


def digest(path):
    with open(path, 'rb') as f:
        return hashlib.file_digest(f, 'sha256').hexdigest()


def main():
    args = sys.argv[1:]
    version, directory, url = args[:3]
    args = args[3:]
    program = None
    while args and args[0] == '--program':
        p_version, package, p_url = args[1:4]
        args = args[4:]
        arch = re.fullmatch(rf'android-vm-{re.escape(p_version)}-(\w+)\.tar\.xz', os.path.basename(package))
        if not arch:
            sys.exit(f'{package}: not android-vm-{p_version}-ARCH.tar.xz')
        if program and program['version'] != p_version:
            sys.exit('one program version')
        program = program or {'version': p_version, 'packages': []}
        program['packages'].append({'arch': arch.group(1), 'url': p_url, 'size': os.path.getsize(package),
                                    'sha256': digest(package)})
    files = []
    for name in FILES:
        stem, ext = os.path.splitext(name)
        served = f'{stem}-{version}{ext}'
        path = os.path.join(directory, served)
        files.append({'name': name, 'url': f'{url.rstrip("/")}/{served}', 'size': os.path.getsize(path),
                      'sha256': digest(path)})
    manifest = {'format': 1, 'version': version, 'notes': ' '.join(args), 'files': files}
    if program:
        manifest['program'] = program
    json.dump(manifest, sys.stdout, ensure_ascii=False, indent=2)
    print()


main()
