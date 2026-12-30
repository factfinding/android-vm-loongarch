// SPDX-License-Identifier: GPL-3.0-or-later
#include "vmview.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>

#include <QMouseEvent>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QQuickItemGrabResult>
#include <QQuickWindow>
#include <QSGSimpleTextureNode>
#include <QSGTexture>
#include <QJsonArray>
#include <QTouchEvent>
#include <QWheelEvent>
#include <QtQuick/qsgtexture_platform.h>
#include <algorithm>
#include <cmath>
#include <list>
#include <utility>

#include "keymap.h"

namespace avm {

namespace {

constexpr quint64 kNoModifier = 0x00ffffffffffffffULL;  // DRM_FORMAT_MOD_INVALID
// Android draws into three or four buffers in turn.
constexpr size_t kCachedTextures = 8;

using ImageTargetTexture = void (*)(GLenum target, void* image);

// A buffer of the virtual machine as a texture, without a copy
class ImportedTexture {
public:
    ImportedTexture(QQuickWindow* window, std::shared_ptr<const DmaBuf> buffer, QString* error)
        : buffer_(std::move(buffer)) {
        QOpenGLContext* gl = QOpenGLContext::currentContext();
        display_ = eglGetCurrentDisplay();
        if (!gl || display_ == EGL_NO_DISPLAY) {
            *error = QStringLiteral("界面没有使用 OpenGL（EGL），不能显示 3D 画面");
            return;
        }
        static const auto createImage =
            reinterpret_cast<PFNEGLCREATEIMAGEKHRPROC>(eglGetProcAddress("eglCreateImageKHR"));
        static const auto toTexture =
            reinterpret_cast<ImageTargetTexture>(eglGetProcAddress("glEGLImageTargetTexture2DOES"));
        if (!createImage || !toTexture) {
            *error = QStringLiteral("显卡驱动不能接收虚拟机的画面");
            return;
        }
        const DmaBuf& b = *buffer_;
        QList<EGLint> a{EGL_WIDTH, b.backing.width(), EGL_HEIGHT, b.backing.height(), EGL_LINUX_DRM_FOURCC_EXT,
                        EGLint(b.fourcc)};
        static constexpr struct {
            EGLint fd, offset, pitch, low, high;
        } kPlane[] = {
            {EGL_DMA_BUF_PLANE0_FD_EXT, EGL_DMA_BUF_PLANE0_OFFSET_EXT, EGL_DMA_BUF_PLANE0_PITCH_EXT,
             EGL_DMA_BUF_PLANE0_MODIFIER_LO_EXT, EGL_DMA_BUF_PLANE0_MODIFIER_HI_EXT},
            {EGL_DMA_BUF_PLANE1_FD_EXT, EGL_DMA_BUF_PLANE1_OFFSET_EXT, EGL_DMA_BUF_PLANE1_PITCH_EXT,
             EGL_DMA_BUF_PLANE1_MODIFIER_LO_EXT, EGL_DMA_BUF_PLANE1_MODIFIER_HI_EXT},
            {EGL_DMA_BUF_PLANE2_FD_EXT, EGL_DMA_BUF_PLANE2_OFFSET_EXT, EGL_DMA_BUF_PLANE2_PITCH_EXT,
             EGL_DMA_BUF_PLANE2_MODIFIER_LO_EXT, EGL_DMA_BUF_PLANE2_MODIFIER_HI_EXT},
            {EGL_DMA_BUF_PLANE3_FD_EXT, EGL_DMA_BUF_PLANE3_OFFSET_EXT, EGL_DMA_BUF_PLANE3_PITCH_EXT,
             EGL_DMA_BUF_PLANE3_MODIFIER_LO_EXT, EGL_DMA_BUF_PLANE3_MODIFIER_HI_EXT},
        };
        for (int i = 0; i < b.planes; i++) {
            a << kPlane[i].fd << b.fd[i] << kPlane[i].offset << EGLint(b.offset[i]) << kPlane[i].pitch
              << EGLint(b.stride[i]);
            if (b.modifier != kNoModifier) {
                a << kPlane[i].low << EGLint(b.modifier & 0xffffffff) << kPlane[i].high
                  << EGLint(b.modifier >> 32);
            }
        }
        a << EGL_NONE;
        image_ = createImage(display_, EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT, nullptr, a.constData());
        if (image_ == EGL_NO_IMAGE_KHR) {
            *error = QStringLiteral("显卡驱动不接受虚拟机的画面（格式 %1，错误 %2）")
                         .arg(b.fourcc, 0, 16)
                         .arg(eglGetError(), 0, 16);
            return;
        }
        QOpenGLFunctions* f = gl->functions();
        f->glGenTextures(1, &id_);
        f->glBindTexture(GL_TEXTURE_2D, id_);
        toTexture(GL_TEXTURE_2D, image_);
        f->glBindTexture(GL_TEXTURE_2D, 0);
        texture_.reset(QNativeInterface::QSGOpenGLTexture::fromNative(id_, window, b.backing,
                                                                      QQuickWindow::TextureIsOpaque));
        if (!texture_) *error = QStringLiteral("不能显示虚拟机的画面");
    }

    ~ImportedTexture() {
        texture_.reset();
        if (id_) {
            if (QOpenGLContext* gl = QOpenGLContext::currentContext()) gl->functions()->glDeleteTextures(1, &id_);
        }
        if (image_ != EGL_NO_IMAGE_KHR) {
            static const auto destroy =
                reinterpret_cast<PFNEGLDESTROYIMAGEKHRPROC>(eglGetProcAddress("eglDestroyImageKHR"));
            destroy(display_, image_);
        }
    }
    Q_DISABLE_COPY_MOVE(ImportedTexture)

    QSGTexture* texture() const { return texture_.get(); }
    bool shows(const DmaBuf& b) const {
        return buffer_->identity() == b.identity() && buffer_->offset[0] == b.offset[0] &&
               buffer_->stride[0] == b.stride[0] && buffer_->backing == b.backing && buffer_->fourcc == b.fourcc &&
               buffer_->modifier == b.modifier;
    }

private:
    // Stays open: while it is, no other buffer can have the same identity.
    std::shared_ptr<const DmaBuf> buffer_;
    EGLDisplay display_ = EGL_NO_DISPLAY;
    EGLImageKHR image_ = EGL_NO_IMAGE_KHR;
    GLuint id_ = 0;
    std::unique_ptr<QSGTexture> texture_;
};

// Lives on the render thread.
class FrameNode : public QSGSimpleTextureNode {
public:
    FrameNode() { setOwnsTexture(false); }

    QString show(QQuickWindow* window, const Frame& f) {
        if (texture() && f.serial == frame_.serial) return {};
        QString error;
        if (f.dmabuf) {
            auto it = std::find_if(imported_.begin(), imported_.end(),
                                   [&](const auto& t) { return t->shows(*f.dmabuf); });
            if (it == imported_.end()) {
                auto t = std::make_unique<ImportedTexture>(window, f.dmabuf, &error);
                if (!error.isEmpty()) return error;
                imported_.push_front(std::move(t));
            } else {
                imported_.splice(imported_.begin(), imported_, it);
            }
            const DmaBuf& b = *f.dmabuf;
            QRectF part = b.visible;
            if (b.y0Top) part.moveTop(b.backing.height() - part.y() - part.height());
            setTexture(imported_.front()->texture());
            setSourceRect(part);
            setTextureCoordinatesTransform(b.y0Top ? MirrorVertically : NoTransform);
            uploaded_.reset();
        } else {
            std::unique_ptr<QSGTexture> t(
                window->createTextureFromImage(f.pixels->image, QQuickWindow::TextureIsOpaque));
            setTexture(t.get());
            setSourceRect(QRectF(QPointF(), f.pixels->image.size()));
            setTextureCoordinatesTransform(NoTransform);
            uploaded_ = std::move(t);
            imported_.clear();
        }
        frame_ = f;  // keeps the pixels until they are in the GPU
        while (imported_.size() > kCachedTextures) imported_.pop_back();
        markDirty(DirtyMaterial);
        return {};
    }

private:
    Frame frame_;
    std::list<std::unique_ptr<ImportedTexture>> imported_;
    std::unique_ptr<QSGTexture> uploaded_;
};

}  // namespace

VmView::VmView(QQuickItem* parent)
    : QQuickItem(parent), touch_([this](DisplayClient::Touch kind, int slot, QPointF p) {
          const QPointF at = toPanel(p, panelSize_, rotation_);
          if (display_) display_->touch(kind, slot, at.x(), at.y());
      }),
      mapper_({[this](QPointF p) { return touch_.place(p); }, [this](int slot, QPointF p) { touch_.shift(slot, p); },
               [this](int slot) { touch_.lift(slot); }}),
      lock_([this](QPointF delta) { moveLook(delta); }) {
    setFlag(ItemHasContents);
    setFlag(ItemIsFocusScope, false);
    setAcceptedMouseButtons(Qt::LeftButton | Qt::RightButton | Qt::MiddleButton | Qt::BackButton |
                            Qt::ForwardButton);
    setAcceptTouchEvents(true);
    setActiveFocusOnTab(false);
    gestureTimer_.setTimerType(Qt::PreciseTimer);
    gestureTimer_.setInterval(TouchInput::kTickMs);
    connect(&gestureTimer_, &QTimer::timeout, this, [this] {
        if (!touch_.tick(TouchInput::kTickMs)) gestureTimer_.stop();
    });
    lookTimer_.setInterval(KeyMapper::kTickMs);
    connect(&lookTimer_, &QTimer::timeout, this, [this] {
        if (!mapper_.tick(KeyMapper::kTickMs)) lookTimer_.stop();
    });
    mapper_.aimingChanged = [this](bool aiming) { onAiming(aiming); };
}

VmView::~VmView() { mapper_.aimingChanged = nullptr; }

void VmView::setDisplay(DisplayClient* display) {
    if (display_ == display) return;
    mapper_.cancel();
    touch_.cancel();
    releaseKeys();
    if (display_) display_->disconnect(this);
    display_ = display;
    if (display_) {
        connect(display_, &DisplayClient::frameChanged, this, &VmView::onFrame);
        connect(display_, &DisplayClient::opened, this, &VmView::onFrame);
        connect(display_, &DisplayClient::closed, this, &VmView::onFrame);
    }
    emit displayChanged();
    onFrame();
}

void VmView::onFrame() {
    const Frame f = display_ ? display_->frame() : Frame();
    panelSize_ = f.size();
    if (const QSize s = rotation_ % 2 ? panelSize_.transposed() : panelSize_; s != screenSize_) {
        screenSize_ = s;
        mapper_.setScreen(s);
        touch_.setScreen(s);
        emit screenSizeChanged();
        emit pictureRectChanged();
    }
    if (hasPicture_ == f.isNull()) {
        hasPicture_ = !f.isNull();
        emit hasPictureChanged();
    }
    update();
}

void VmView::setScreenRotation(int rotation) {
    rotation &= 3;
    if (rotation == rotation_) return;
    mapper_.cancel();
    touch_.cancel();
    rotation_ = rotation;
    emit screenRotationChanged();
    onFrame();
}

QPointF VmView::toPanel(QPointF p, QSizeF panel, int rotation) {
    switch (rotation) {
        case 1:
            return {panel.width() - p.y(), p.x()};
        case 2:
            return {panel.width() - p.x(), panel.height() - p.y()};
        case 3:
            return {p.y(), panel.height() - p.x()};
        default:
            return p;
    }
}

void VmView::grabScreen(std::function<void(const QImage&)> done) {
    const QRectF r = pictureRect();
    const qreal scale = r.isEmpty() ? 0 : screenSize_.width() / r.width();
    const auto grab = r.isEmpty() ? nullptr : grabToImage((size() * scale).toSize());
    if (!grab) {
        done({});
        return;
    }
    const QRect part(QPointF(r.topLeft() * scale).toPoint(), screenSize_);
    // The result lives as long as this connection.
    connect(grab.data(), &QQuickItemGrabResult::ready, this,
            [grab, part, done = std::move(done)] {
                QImage image = grab->image().copy(part);
                // Android's picture has no transparency. The byte for it can have any value.
                const QImage::Format f = image.format();
                if (f == QImage::Format_RGBA8888 || f == QImage::Format_RGBA8888_Premultiplied)
                    image.reinterpretAsFormat(QImage::Format_RGBX8888);
                else if (f == QImage::Format_ARGB32 || f == QImage::Format_ARGB32_Premultiplied)
                    image.reinterpretAsFormat(QImage::Format_RGB32);
                done(image);
            },
            Qt::SingleShotConnection);
}

void VmView::setRenderError(const QString& error) {
    if (renderError_ == error) return;
    renderError_ = error;
    if (!error.isEmpty()) qWarning("%s", qPrintable(error));
    emit renderErrorChanged();
}

QRectF VmView::pictureRect() const {
    if (screenSize_.isEmpty() || size().isEmpty()) return {};
    const QSizeF s = QSizeF(screenSize_).scaled(size(), Qt::KeepAspectRatio);
    // On whole pixels of the monitor, so that a picture in its own size stays sharp
    const qreal ratio = window() ? window()->effectiveDevicePixelRatio() : 1;
    const auto whole = [ratio](qreal v) { return std::round(v * ratio) / ratio; };
    return {whole((width() - s.width()) / 2), whole((height() - s.height()) / 2), whole(s.width()),
            whole(s.height())};
}

QPointF VmView::toScreen(QPointF p) const {
    const QRectF r = pictureRect();
    if (r.isEmpty()) return {};
    return {(p.x() - r.x()) * screenSize_.width() / r.width(), (p.y() - r.y()) * screenSize_.height() / r.height()};
}

QSGNode* VmView::updatePaintNode(QSGNode* node, UpdatePaintNodeData*) {
    const Frame f = display_ ? display_->frame() : Frame();
    const QRectF r = pictureRect();
    if (f.isNull() || r.isEmpty()) {
        delete node;
        return nullptr;
    }
    auto* turn = static_cast<QSGTransformNode*>(node);
    if (!turn) {
        turn = new QSGTransformNode;
        turn->appendChildNode(new FrameNode);
    }
    auto* n = static_cast<FrameNode*>(turn->firstChild());
    const QString error = n->show(window(), f);
    QMetaObject::invokeMethod(this, [this, error] { setRenderError(error); }, Qt::QueuedConnection);
    if (!n->texture()) {
        delete turn;
        return nullptr;
    }
    const qreal ratio = window()->effectiveDevicePixelRatio();
    const bool exact = qAbs(r.width() * ratio - screenSize_.width()) < 1;
    n->setFiltering(exact ? QSGTexture::Nearest : QSGTexture::Linear);
    // The picture as it comes, around the same middle, and then turned
    QRectF unturned = r;
    if (rotation_ % 2) unturned.setSize(r.size().transposed());
    unturned.moveCenter(r.center());
    n->setRect(unturned);
    QMatrix4x4 m;
    m.translate(float(r.center().x()), float(r.center().y()));
    m.rotate(-90.0f * float(rotation_), 0, 0, 1);
    m.translate(float(-r.center().x()), float(-r.center().y()));
    turn->setMatrix(m);
    rendered_ = f.serial;
    return turn;
}

void VmView::itemChange(ItemChange change, const ItemChangeData& value) {
    if (change == ItemSceneChange) {
        if (window()) window()->disconnect(this);
        if (value.window) {
            // On the render thread
            connect(
                value.window, &QQuickWindow::frameSwapped, this,
                [this] {
                    if (DisplayClient* d = display_) d->frameShown(rendered_);
                },
                Qt::DirectConnection);
        }
    }
    QQuickItem::itemChange(change, value);
}

namespace {
int linuxButton(int qtButton) {
    switch (qtButton) {
        case Qt::LeftButton: return buttons::kLeft;
        case Qt::RightButton: return buttons::kRight;
        case Qt::MiddleButton: return buttons::kMiddle;
        case Qt::BackButton: return buttons::kSide;
        case Qt::ForwardButton: return buttons::kExtra;
        default: return 0;
    }
}
}  // namespace

void VmView::geometryChange(const QRectF& now, const QRectF& before) {
    QQuickItem::geometryChange(now, before);
    if (now.size() != before.size()) emit pictureRectChanged();
}

QVariantList VmView::keyMapping() const { return mapper_.mapping().toJson().toVariantList(); }

void VmView::setKeyMapping(const QVariantList& mapping) {
    const KeyMapping m = KeyMapping::fromJson(QJsonArray::fromVariantList(mapping));
    if (m == mapper_.mapping()) return;
    mapper_.setMapping(m);
    emit keyMappingChanged();
}

void VmView::setMappingOn(bool on) {
    if (on == mappingOn_) return;
    if (!on) mapper_.cancel();
    mappingOn_ = on;
    emit mappingOnChanged();
}

void VmView::onAiming(bool aiming) {
    if (aiming && window()) {
        lock_.lock(window(), mapToGlobal(pictureRect().center()).toPoint());
    } else {
        lock_.unlock();
        lookTimer_.stop();
    }
    emit aimingChanged();
}

void VmView::moveLook(QPointF delta) {
    if (!mapper_.isAiming()) return;
    mapper_.look(delta);
    if (!lookTimer_.isActive()) lookTimer_.start();
}

void VmView::aimButton(int qtButton, bool down) {
    if (mappingOn_) mapper_.button(linuxButton(qtButton), down);
}

void VmView::aimPointer(QPointF global) { lock_.pointerAt(global); }

void VmView::mousePressEvent(QMouseEvent* e) {
    forceActiveFocus(Qt::MouseFocusReason);
    // A button can turn aiming on.
    if (mappingOn_ && mapper_.button(linuxButton(e->button()), true)) return;
    if (e->button() == Qt::LeftButton && pictureRect().contains(e->position()))
        touch_.press(toScreen(e->position()));
    else if (e->button() == Qt::RightButton)
        emit backRequested();
}

void VmView::mouseMoveEvent(QMouseEvent* e) { touch_.move(toScreen(e->position())); }

void VmView::mouseReleaseEvent(QMouseEvent* e) {
    if (mapper_.button(linuxButton(e->button()), false)) return;
    if (e->button() != Qt::LeftButton) return;
    touch_.move(toScreen(e->position()));
    touch_.release();
}

void VmView::mouseUngrabEvent() { touch_.release(); }

void VmView::touchEvent(QTouchEvent* e) {
    if (e->type() == QEvent::TouchCancel) {
        touch_.cancel();
        return;
    }
    if (e->type() == QEvent::TouchBegin) forceActiveFocus(Qt::MouseFocusReason);
    for (const QEventPoint& p : e->points()) {
        const QPointF at = toScreen(p.position());
        switch (p.state()) {
            case QEventPoint::Pressed:
                if (pictureRect().contains(p.position())) touch_.finger(DisplayClient::Touch::Begin, p.id(), at);
                break;
            case QEventPoint::Updated:
                touch_.finger(DisplayClient::Touch::Update, p.id(), at);
                break;
            case QEventPoint::Released:
                touch_.finger(DisplayClient::Touch::End, p.id(), at);
                break;
            default:
                break;
        }
    }
    e->accept();
}

void VmView::touchUngrabEvent() { touch_.cancel(); }

void VmView::wheelEvent(QWheelEvent* e) {
    const QPointF p = e->position();
    // Alt turns the vertical wheel into a horizontal one in Qt.
    const int delta = e->angleDelta().y() ? e->angleDelta().y() : e->angleDelta().x();
    if (delta && pictureRect().contains(p)) {
        touch_.wheel(toScreen(p), delta / 120.0, e->modifiers() & Qt::ControlModifier);
        if (!gestureTimer_.isActive()) gestureTimer_.start();
    }
    e->accept();
}

void VmView::key(QKeyEvent* e, bool down) {
    e->accept();
    if (e->isAutoRepeat()) return;  // Android repeats by itself.
    const int k = linuxFromNative(e->nativeScanCode());
    // F12 turns the mapping off and on, for instance to type a message in a game.
    constexpr int kF12 = 88;
    if (k == kF12 && !mapper_.mapping().isEmpty()) {
        if (down) setMappingOn(!mappingOn_);
        return;
    }
    if (down ? mappingOn_ && mapper_.key(k, true) : mapper_.key(k, false)) {
        if (!lookTimer_.isActive()) lookTimer_.start();  // sticks move in steps
        return;
    }
    const int q = qnumFromLinux(k);
    if (!q || !display_) return;
    if (down)
        pressedKeys_.insert(q);
    else if (!pressedKeys_.remove(q))
        return;  // went down somewhere else
    display_->key(q, down);
}

void VmView::keyPressEvent(QKeyEvent* e) { key(e, true); }
void VmView::keyReleaseEvent(QKeyEvent* e) { key(e, false); }

void VmView::releaseKeys() {
    for (int q : std::exchange(pressedKeys_, {})) {
        if (display_) display_->key(q, false);
    }
}

void VmView::focusOutEvent(QFocusEvent* e) {
    mapper_.cancel();
    releaseKeys();
    touch_.cancel();
    QQuickItem::focusOutEvent(e);
}

void VmView::tapKey(int linuxKey) { tapKeys({linuxKey}); }

void VmView::tapKeys(const QList<int>& linuxKeys) {
    if (!display_) return;
    for (int k : linuxKeys) display_->key(qnumFromLinux(k), true);
    for (auto k = linuxKeys.rbegin(); k != linuxKeys.rend(); ++k) display_->key(qnumFromLinux(*k), false);
}

}  // namespace avm
