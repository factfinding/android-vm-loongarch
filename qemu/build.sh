#!/bin/bash
# Build the QEMU and the virglrenderer that the packages for LoongArch bring along, with our patches (patches/).
# Runs on LoongArch in openEuler 24.03 (glibc 2.38), in the container of docker/Dockerfile or a root of the same system.
# It also needs these packages:
#   dnf install SDL2-devel wayland-devel libxkbcommon-devel alsa-lib-devel pulseaudio-libs-devel libcap-ng-devel \
#       liburing-devel libpng-devel openssl-devel vulkan-headers vulkan-loader-devel python3-pyyaml
# /src is a work directory with this script, patches/ and the archives:
#   ac5e74d157830eb8bee44c6a6bf3ad49774ef0dd2a72bdad74a8f20308b52a95  https://dri.freedesktop.org/libdrm/libdrm-2.4.134.tar.xz
#   065bc56e89e6f631f96101cd62eba0748e48eb888b434edc86e89d05395e76f3  https://gitlab.freedesktop.org/virgl/virglrenderer/-/archive/1.3.0/virglrenderer-1.3.0.tar.gz
#   baae6eac4a6dbeffaff194e23f0fe7f72514480071bb2d0f0e9b70c3b4aaded5  https://download.qemu.org/qemu-11.2.0.tar.xz
#   ed5ef34cda36cfa2f3a340f07cac7e7814f91c7f3c411f6d3562323a866c5c66  https://www.python.org/ftp/python/3.13.9/Python-3.13.9.tar.xz
# Result: /src/inst. scripts/bundle.py takes the QEMU whose bin directory is first in PATH (and needs /src/inst/lib64 in
# LD_LIBRARY_PATH).
set -eu
export LC_ALL=C; J=${JOBS:-8}; P=/src/inst; cd /src
for a in libdrm-2.4.134.tar.xz virglrenderer-1.3.0.tar.gz qemu-11.2.0.tar.xz; do d=${a%.tar.*}; [ -d $d ] || tar -xf $a; done
for p in /src/patches/*.patch; do [ -e "$p" ] || continue; m=$(basename $p); t=${m%%--*}
    [ -e $t/.$m ] || { patch -d $t -p1 < $p; touch $t/.$m; }; done

export PKG_CONFIG_PATH=$P/lib64/pkgconfig:$P/lib/pkgconfig
# virglrenderer needs libdrm_amdgpu 2.4.121; only to link, the host's own library is used at run time
if [ ! -e $P/.libdrm ]; then
    cd libdrm-2.4.134
    meson setup build --prefix=$P --libdir=lib64 --buildtype=release -Damdgpu=enabled -Dradeon=disabled -Dnouveau=disabled \
        -Dintel=disabled -Dvmwgfx=disabled -Detnaviv=disabled -Dtests=false -Dman-pages=disabled -Dcairo-tests=disabled -Dvalgrind=disabled
    ninja -C build -j$J install; touch $P/.libdrm; cd ..
fi
if [ ! -e $P/.virgl ]; then
    cd virglrenderer-1.3.0
    meson setup build --prefix=$P --libdir=lib64 --buildtype=release -Dplatforms=egl -Dvenus=true \
        -Ddrm-renderers=amdgpu-experimental -Dtests=false
    ninja -C build -j$J install; touch $P/.virgl; cd ..
fi

# QEMU 11.2 is configured with Python 3.12 or later; openEuler 24.03 has 3.11
PY=/opt/python/bin/python3.13
if [ ! -x $PY ]; then
    tar -xf Python-3.13.9.tar.xz -C /tmp; cd /tmp/Python-3.13.9
    ./configure --prefix=/opt/python --with-ensurepip=install > /tmp/py-conf.log; make -j$J > /tmp/py-make.log 2>&1; make install > /tmp/py-inst.log 2>&1
    cd /src; rm -rf /tmp/Python-3.13.9; $PY --version
fi

cd qemu-11.2.0; mkdir -p build; cd build
[ -e build.ninja ] || ../configure --python=$PY --prefix=$P --libdir=lib64 --target-list=loongarch64-softmmu \
    --without-default-features --disable-docs --disable-werror --enable-tcg --enable-kvm --enable-system --enable-tools \
    --enable-fdt=internal --enable-pixman --enable-opengl --enable-virglrenderer --enable-sdl --enable-slirp --enable-png \
    --enable-vhost-kernel --enable-vhost-net --enable-linux-io-uring --enable-alsa --enable-pa \
    --audio-drv-list=pa,alsa,sdl --enable-attr --enable-trace-backends=log --enable-vnc --enable-hmp --enable-dbus-display --enable-gio
ninja -j$J
ninja install

# License texts and our changes, which bundle.py puts next to the programs
L=$P/share/licenses; rm -rf $L; mkdir -p $L/qemu $L/virglrenderer
cp /src/qemu-11.2.0/{COPYING,COPYING.LIB,LICENSE} /src/patches/qemu-*.patch $L/qemu/
cp /src/virglrenderer-1.3.0/COPYING /src/patches/virglrenderer-*.patch $L/virglrenderer/
