// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QImage>
#include <QPointer>
#include <QQuickItem>
#include <QSet>
#include <QTimer>
#include <atomic>
#include <functional>

#include "displayclient.h"
#include "touchinput.h"

namespace avm {

// Android's screen in a window. The picture keeps its shape; the rest of the item stays empty.
class VmView : public QQuickItem {
    Q_OBJECT
    Q_PROPERTY(avm::DisplayClient* display READ display WRITE setDisplay NOTIFY displayChanged)
    Q_PROPERTY(QSize screenSize READ screenSize NOTIFY screenSizeChanged)
    Q_PROPERTY(bool hasPicture READ hasPicture NOTIFY hasPictureChanged)
    Q_PROPERTY(QString renderError READ renderError NOTIFY renderErrorChanged)
public:
    explicit VmView(QQuickItem* parent = nullptr);
    ~VmView() override;

    DisplayClient* display() const { return display_; }
    void setDisplay(DisplayClient* display);
    QSize screenSize() const { return screenSize_; }
    bool hasPicture() const { return hasPicture_; }
    QString renderError() const { return renderError_; }

    // A key that the keyboard may not have, see keys in keymap.h
    Q_INVOKABLE void tapKey(int linuxKey);
    Q_INVOKABLE void tapKeys(const QList<int>& linuxKeys);

    // Android's screen in its own size, without the empty parts of the item. Null when there is no picture.
    void grabScreen(std::function<void(const QImage&)> done);

signals:
    void displayChanged();
    void screenSizeChanged();
    void hasPictureChanged();
    void renderErrorChanged();
    void backRequested();  // the right mouse button

protected:
    QSGNode* updatePaintNode(QSGNode* node, UpdatePaintNodeData*) override;
    void itemChange(ItemChange change, const ItemChangeData& value) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void mouseUngrabEvent() override;
    void touchEvent(QTouchEvent* e) override;
    void touchUngrabEvent() override;
    void wheelEvent(QWheelEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;
    void keyReleaseEvent(QKeyEvent* e) override;
    void focusOutEvent(QFocusEvent* e) override;

private:
    QRectF pictureRect() const;
    QPointF toScreen(QPointF p) const;
    void onFrame();
    void key(QKeyEvent* e, bool down);
    void releaseKeys();
    void setRenderError(const QString& error);

    QPointer<DisplayClient> display_;
    TouchInput touch_;
    QTimer gestureTimer_;
    QSet<int> pressedKeys_;
    QSize screenSize_;
    bool hasPicture_ = false;
    QString renderError_;
    std::atomic<quint64> rendered_{0};
};

}  // namespace avm
