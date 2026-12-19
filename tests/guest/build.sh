#!/bin/bash
# Build the test guest for this computer's processor: build.sh OUT. Makes OUT/vmlinuz and OUT/initrd.
# The kernel is Alpine's small one for virtual machines; nothing else of Alpine is used.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
out=$1; mirror=${ALPINE_MIRROR:-https://dl-cdn.alpinelinux.org/alpine}; branch=${ALPINE_BRANCH:-v3.23}
repo=$mirror/$branch/main/$(uname -m)
work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
mkdir -p "$out" "$work/apk" "$work/root/modules"
version=$(curl -fsSL "$repo/APKINDEX.tar.gz" | tar -xzO APKINDEX | awk -F: '$1=="P"{p=$2} $1=="V"&&p=="linux-virt"{print $2}')
curl -fsSL -o "$work/k.apk" "$repo/linux-virt-$version.apk"
tar -xzf "$work/k.apk" -C "$work/apk" 2> /dev/null
cp "$work/apk/boot/vmlinuz-virt" "$out/vmlinuz"
mods=$(echo "$work"/apk/lib/modules/*)
python3 - "$mods" "$work/root/modules" virtio_pci virtio_gpu virtio_input virtio_console evdev <<'PY'
# The modules with all that they need, in the order of loading
import gzip, os, sys
mods, out, names = sys.argv[1], sys.argv[2], sys.argv[3:]
deps = {}
for line in open(mods + '/modules.dep'):
    m, _, d = line.partition(':')
    deps[m] = d.split()
builtin = {os.path.basename(l.strip()).split('.')[0].replace('-', '_') for l in open(mods + '/modules.builtin')}
name = lambda m: os.path.basename(m).split('.')[0].replace('-', '_')
order = []
for n in names:
    found = [m for m in deps if name(m) == n]
    if not found:
        print(n, 'is in the kernel' if n in builtin else 'MISSING')
        continue
    for m in list(reversed(deps[found[0]])) + found:
        if m not in order: order.append(m)
for m in order:
    data = open(f'{mods}/{m}', 'rb').read()
    if m.endswith('.gz'): data = gzip.decompress(data)
    open(f'{out}/{name(m)}.ko', 'wb').write(data)
open(out + '/list', 'w').write(''.join(name(m) + '.ko\n' for m in order))
PY
gcc -O2 -Wall -Wextra -static -o "$work/root/init" "$here/init.c"
(cd "$work/root" && find . | cpio -o -H newc --quiet | gzip -1) > "$out/initrd"
echo "test guest: linux-virt $version, $(wc -l < "$work/root/modules/list") modules, $(du -h "$out/initrd" | cut -f1)"
