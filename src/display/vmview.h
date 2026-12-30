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
#include "keymapper.h"
#include "pointerlock.h"
#include "touchinput.h"

namespace avm {

// Android's screen in a window. The picture keeps its shape; the rest of the item stays empty.
class VmView : public QQuickItem {
    Q_OBJECT
    Q_PROPERTY(avm::DisplayClient* display READ display WRITE setDisplay NOTIFY displayChanged)
    // As Android has turned it: a screen of 1920 x 1080 is 1080 x 1920 with an upright application.
    Q_PROPERTY(QSize screenSize READ screenSize NOTIFY screenSizeChanged)
    // How far Android's drawing is turned clockwise in the picture, in steps of 90 degrees. The view turns it back.
    Q_PROPERTY(int screenRotation READ screenRotation WRITE setScreenRotation NOTIFY screenRotationChanged)
    Q_PROPERTY(bool hasPicture READ hasPicture NOTIFY hasPictureChanged)
    Q_PROPERTY(QString renderError READ renderError NOTIFY renderErrorChanged)
    // Where Android's screen is in the item
    Q_PROPERTY(QRectF pictureRect READ pictureRect NOTIFY pictureRectChanged)
    // The key mapping of the application in front, see KeyMapping::toJson()
    Q_PROPERTY(QVariantList keyMapping READ keyMapping WRITE setKeyMapping NOTIFY keyMappingChanged)
    // Off while the user changes the mapping, or with F12
    Q_PROPERTY(bool mappingOn READ isMappingOn WRITE setMappingOn NOTIFY mappingOnChanged)
    // The mouse turns the view of a game: the pointer is hidden and held in the window.
    Q_PROPERTY(bool aiming READ isAiming NOTIFY aimingChanged)
public:
    explicit VmView(QQuickItem* parent = nullptr);
    ~VmView() override;

    DisplayClient* display() const { return display_; }
    void setDisplay(DisplayClient* display);
    QSize screenSize() const { return screenSize_; }
    int screenRotation() const { return rotation_; }
    void setScreenRotation(int rotation);
    bool hasPicture() const { return hasPicture_; }
    QString renderError() const { return renderError_; }
    QVariantList keyMapping() const;
    void setKeyMapping(const QVariantList& mapping);
    bool isMappingOn() const { return mappingOn_; }
    void setMappingOn(bool on);
    bool isAiming() const { return mapper_.isAiming(); }

    // While aiming the window covers itself with an area that takes the mouse and gives it here: a Qt::MouseButton,
    // and global positions.
    Q_INVOKABLE void aimButton(int qtButton, bool down);
    Q_INVOKABLE void aimPointer(QPointF global);
    // See keyName() in keymapping.h
    Q_INVOKABLE QString keyName(int linuxKey) const { return avm::keyName(linuxKey); }

    // A key that the keyboard may not have, see keys in keymap.h
    Q_INVOKABLE void tapKey(int linuxKey);
    Q_INVOKABLE void tapKeys(const QList<int>& linuxKeys);

    // Android's screen in its own size, without the empty parts of the item. Null when there is no picture.
    void grabScreen(std::function<void(const QImage&)> done);

    // Where a point of the turned screen is in the picture, which has the size panel.
    static QPointF toPanel(QPointF p, QSizeF panel, int rotation);

signals:
    void displayChanged();
    void screenSizeChanged();
    void screenRotationChanged();
    void hasPictureChanged();
    void renderErrorChanged();
    void pictureRectChanged();
    void keyMappingChanged();
    void mappingOnChanged();
    void aimingChanged();
    void backRequested();  // the right mouse button

protected:
    QSGNode* updatePaintNode(QSGNode* node, UpdatePaintNodeData*) override;
    void itemChange(ItemChange change, const ItemChangeData& value) override;
    void geometryChange(const QRectF& now, const QRectF& before) override;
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
    void onAiming(bool aiming);
    void moveLook(QPointF delta);
    QPointF toScreen(QPointF p) const;
    void onFrame();
    void key(QKeyEvent* e, bool down);
    void releaseKeys();
    void setRenderError(const QString& error);

    QPointer<DisplayClient> display_;
    TouchInput touch_;
    QTimer gestureTimer_;
    QSet<int> pressedKeys_;
    KeyMapper mapper_;
    PointerLock lock_;
    QTimer lookTimer_;
    bool mappingOn_ = true;
    QSize screenSize_;
    QSize panelSize_;
    int rotation_ = 0;
    bool hasPicture_ = false;
    QString renderError_;
    std::atomic<quint64> rendered_{0};
};

}  // namespace avm
