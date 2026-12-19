// SPDX-License-Identifier: GPL-3.0-or-later
#include "frame.h"

#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace avm {

DmaBuf::~DmaBuf() {
    for (int f : fd) {
        if (f >= 0) close(f);
    }
}

quint64 DmaBuf::identity() const {
    struct stat st;
    return planes > 0 && fstat(fd[0], &st) == 0 ? st.st_ino : 0;
}

Pixels::~Pixels() {
    image = {};
    if (map) munmap(map, mapSize);
}

QImage::Format imageFormat(quint32 f) {
    // PIXMAN_FORMAT(bpp, type, a, r, g, b); the types ARGB and ABGR are 2 and 3. On a little endian machine.
    constexpr auto code = [](quint32 bpp, quint32 type, quint32 a, quint32 r, quint32 g, quint32 b) {
        return bpp << 24 | type << 16 | a << 12 | r << 8 | g << 4 | b;
    };
    switch (f) {
        case code(32, 2, 0, 8, 8, 8):  // x8r8g8b8
            return QImage::Format_RGB32;
        case code(32, 2, 8, 8, 8, 8):  // a8r8g8b8. The screen has nothing behind it.
            return QImage::Format_RGB32;
        case code(32, 3, 0, 8, 8, 8):  // x8b8g8r8
        case code(32, 3, 8, 8, 8, 8):  // a8b8g8r8
            return QImage::Format_RGBX8888;
        case code(16, 2, 0, 5, 6, 5):
            return QImage::Format_RGB16;
        default:
            return QImage::Format_Invalid;
    }
}

}  // namespace avm
