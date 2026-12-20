#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Write the manifest of an Android image, which the program reads from kManifestUrl (src/core/appinfo.h).

    manifest.py VERSION DIRECTORY URL [NOTES] > manifest.json

DIRECTORY holds system-VERSION.img, vendor-VERSION.img, ramdisk-VERSION.img and vmlinux-VERSION.efi, and URL is the
directory on the server that gets them. The version is in the names, so that a download that is under way does not
get another file when a new image comes out. The addresses are complete, because GitHub redirects the manifest.
"""
import hashlib
import json
import os
import sys

FILES = ('system.img', 'vendor.img', 'ramdisk.img', 'vmlinux.efi')


def main():
    version, directory, url = sys.argv[1:4]
    files = []
    for name in FILES:
        stem, ext = os.path.splitext(name)
        served = f'{stem}-{version}{ext}'
        path = os.path.join(directory, served)
        with open(path, 'rb') as f:
            digest = hashlib.file_digest(f, 'sha256').hexdigest()
        files.append({'name': name, 'url': f'{url.rstrip("/")}/{served}', 'size': os.path.getsize(path), 'sha256': digest})
    json.dump({'format': 1, 'version': version, 'notes': ' '.join(sys.argv[4:]), 'files': files}, sys.stdout,
              ensure_ascii=False, indent=2)
    print()


main()
