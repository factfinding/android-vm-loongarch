# The environment that the app is built and tested in. The base is the same system as for the bundled QEMU, so
# that the program runs on every distribution with glibc 2.38 or newer.
FROM openeuler/openeuler:24.03-lts-sp4 AS system
# A mirror near you, for example https://mirrors.tuna.tsinghua.edu.cn/openeuler. The packages are signed.
ARG MIRROR=https://repo.openeuler.org
RUN sed -i -e "s#^baseurl=https\?://repo.openeuler.org#baseurl=$MIRROR#" -e '/^metalink=/d' /etc/yum.repos.d/*.repo

FROM system AS qemu-source
ARG QEMU=11.2.0
RUN curl -fsSL --retry 5 -o /q.tar.xz https://download.qemu.org/qemu-$QEMU.tar.xz

FROM system AS base
RUN dnf -y install --setopt=install_weak_deps=False \
        gcc-c++ cmake ninja-build meson git python3 python3-pip diffutils findutils patch make pkgconf file which \
        qt6-qtbase-devel qt6-qtbase-private-devel qt6-qtdeclarative-devel qt6-qtwayland-devel qt6-qtsvg-devel qt6-qttools-devel \
        glib2-devel libdrm-devel libepoxy-devel mesa-libgbm-devel mesa-libEGL-devel mesa-dri-drivers mesa-libGL-devel \
        pixman-devel libslirp-devel dbus-daemon xorg-x11-server-Xvfb ImageMagick google-noto-sans-cjk-ttc-fonts \
        clang-tools-extra flex bison xz bzip2 cpio glibc-static \
    && dnf clean all

# QEMU for the computer at hand, only to test against. The app's own build for LoongArch comes from elsewhere.
FROM base AS qemu
COPY --from=qemu-source /q.tar.xz /tmp/
# The system has Python 3.11. QEMU asks for 3.12, but its build works with this one.
RUN cd /tmp && tar xf q.tar.xz && cd qemu-* \
    && sed -i -E 's/\(3, ?12\)/(3, 11)/' configure python/scripts/*.py \
    && sed -i -E 's/>= ?3\.12/>=3.11/' $(grep -lE '>= ?3\.12' python/setup.cfg python/pyproject.toml python/setup.py pythondeps.toml 2>/dev/null) \
    && ./configure --prefix=/opt/qemu --target-list=$(uname -m)-softmmu --without-default-features \
        --enable-system --enable-kvm --enable-tcg --enable-fdt=internal --enable-pixman --enable-slirp --enable-dbus-display --enable-opengl \
        --enable-gio --enable-tools --disable-docs --disable-werror \
    && make -j6 && make install && rm -rf /tmp/*

FROM base
RUN dnf -y install patchelf && dnf clean all
COPY --from=qemu /opt/qemu /opt/qemu
ENV PATH=/opt/qemu/bin:$PATH LANG=C.UTF-8
