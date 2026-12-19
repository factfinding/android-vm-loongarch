// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QImage>
#include <QRect>
#include <QSize>
#include <memory>

namespace avm {

// A picture in the GPU's memory
struct DmaBuf {
    static constexpr int kMaxPlanes = 4;
    int fd[kMaxPlanes] = {-1, -1, -1, -1};
    quint32 offset[kMaxPlanes] = {};
    quint32 stride[kMaxPlanes] = {};
    int planes = 0;
    quint32 fourcc = 0;
    quint64 modifier = 0;
    QSize backing;       // the whole buffer
    QRect visible;       // the part that is the screen
    // QEMU's y0_top: true when the first line in memory is the bottom of the screen (OpenGL drew it)
    bool y0Top = false;

    DmaBuf() = default;
    ~DmaBuf();
    Q_DISABLE_COPY_MOVE(DmaBuf)

    // The same for every descriptor of one buffer
    quint64 identity() const;
};

// Pixels that QEMU and this program share, or a copy of them
struct Pixels {
    QImage image;  // without a copy of the data below
    QByteArray copy;
    void* map = nullptr;
    size_t mapSize = 0;

    Pixels() = default;
    ~Pixels();
    Q_DISABLE_COPY_MOVE(Pixels)
};

// What Android shows. At most one of the two is set.
struct Frame {
    std::shared_ptr<const DmaBuf> dmabuf;
    std::shared_ptr<const Pixels> pixels;
    quint64 serial = 0;  // another one for every change of the content
    // How many times the guest, or QEMU in its place, has shown another buffer since the display was opened. The
    // first one after the guest's start is QEMU's: it only says that there is no picture yet.
    quint64 scanouts = 0;

    bool isNull() const { return !dmabuf && !pixels; }
    QSize size() const {
        return dmabuf ? dmabuf->visible.size() : pixels ? pixels->image.size() : QSize();
    }
};

// pixman's format codes, as QEMU sends them; Format_Invalid for those that no display of ours has
QImage::Format imageFormat(quint32 pixmanFormat);

}  // namespace avm
