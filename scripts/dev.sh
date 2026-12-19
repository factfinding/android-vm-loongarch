#!/bin/bash
# Build and test in the container of docker/Dockerfile, on any Linux with Docker:
#   dev.sh image          make the container image (MIRROR=... for a nearer openEuler mirror)
#   dev.sh build          compile
#   dev.sh test [ARGS]    compile, then run the tests; ARGS go to ctest
#   dev.sh bundle OUT     compile and make a directory in OUT that runs on other distributions
#   dev.sh try-bundle     make one and run the interface test with it on a plain Debian
#   dev.sh run CMD...     run something in the container
# SANITIZE=1 builds and tests with the memory checks of the compiler.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
image=${IMAGE:-android-vm-app-dev} build=/build jobs=${JOBS:-6} options=
[ -z "${SANITIZE:-}" ] || { build=/build/asan options="-DSANITIZE=ON"; }
configure="cmake -S /src -B $build -G Ninja $options > /build/cmake.log || { tail -30 /build/cmake.log; exit 1; }"
in_container() {
    local kvm=()
    [ -e /dev/kvm ] && kvm=(--device /dev/kvm)
    docker run --rm --init "${kvm[@]}" -v "$root":/src:ro -v android-vm-app-build:/build -e ALPINE_MIRROR \
        ${OUT:+-v "$OUT":/out} "$image" bash -c "$1"
}
# In braces, so that bash has read all of it before it starts: the file may change meanwhile.
{
case ${1:-} in
image) docker build ${MIRROR:+--build-arg MIRROR="$MIRROR"} -t "$image" "$root/docker" ;;
build) in_container "$configure; ninja -C $build -k 0 -j$jobs" ;;
test)
    shift
    in_container "$configure
        ninja -C $build -k 0 -j$jobs || exit 1
        [ /build/guest/initrd -nt /src/tests/guest/init.c ] || bash /src/tests/guest/build.sh /build/guest || exit 1
        export AVM_QEMU=\$(command -v qemu-system-\$(uname -m)) AVM_TEST_KERNEL=/build/guest/vmlinuz AVM_TEST_INITRD=/build/guest/initrd
        cd $build && ASAN_OPTIONS=detect_leaks=0 QT_QUICK_BACKEND=software ctest --output-on-failure $*" ;;
bundle)
    OUT=$(mkdir -p "$2" && cd "$2" && pwd) in_container "$configure; ninja -C $build -j$jobs && python3 /src/scripts/bundle.py $build /out/android-vm"
    ;;
try-bundle)
    in_container "$configure; ninja -C $build -j$jobs && python3 /src/scripts/bundle.py $build /build/bundle/android-vm $build/tests/ui_test
        [ /build/guest/initrd -nt /src/tests/guest/init.c ] || bash /src/tests/guest/build.sh /build/guest"
    docker build -q ${DEBIAN_MIRROR:+--build-arg MIRROR="$DEBIAN_MIRROR"} -t "$image-debian" -f "$root/docker/Dockerfile.debian" "$root/docker"
    image=$image-debian in_container "cd /build/bundle/android-vm/bin
        export AVM_QEMU=\$PWD/qemu-system-\$(uname -m) AVM_TEST_KERNEL=/build/guest/vmlinuz AVM_TEST_INITRD=/build/guest/initrd
        xvfb-run -a -s '-screen 0 1600x1000x24' env QT_QPA_PLATFORM=xcb ./ui_test"
    ;;
run) shift; in_container "$*" ;;
*) sed -n '2,10s/^# \?//p' "$0"; exit 2 ;;
esac
exit
}
