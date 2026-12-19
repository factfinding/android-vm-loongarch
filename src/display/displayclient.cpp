// SPDX-License-Identifier: GPL-3.0-or-later
#include "displayclient.h"

#include <errno.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <mutex>
#include <thread>
#include <utility>

// gio uses "signals" as a name.
#undef signals
#include <gio/gio.h>
#include <gio/gunixfdlist.h>
#define signals Q_SIGNALS

namespace avm {

namespace {

constexpr char kConsolePath[] = "/org/qemu/Display1/Console_0";
constexpr char kListenerPath[] = "/org/qemu/Display1/Listener";

// The part of QEMU's ui/dbus-display1.xml that a viewer implements
constexpr char kListenerXml[] = R"(<node>
  <interface name="org.qemu.Display1.Listener">
    <method name="Scanout">
      <arg type="u" name="width" direction="in"/><arg type="u" name="height" direction="in"/>
      <arg type="u" name="stride" direction="in"/><arg type="u" name="pixman_format" direction="in"/>
      <arg type="ay" name="data" direction="in"/>
    </method>
    <method name="Update">
      <arg type="i" name="x" direction="in"/><arg type="i" name="y" direction="in"/>
      <arg type="i" name="width" direction="in"/><arg type="i" name="height" direction="in"/>
      <arg type="u" name="stride" direction="in"/><arg type="u" name="pixman_format" direction="in"/>
      <arg type="ay" name="data" direction="in"/>
    </method>
    <method name="ScanoutDMABUF">
      <arg type="h" name="dmabuf" direction="in"/>
      <arg type="u" name="width" direction="in"/><arg type="u" name="height" direction="in"/>
      <arg type="u" name="stride" direction="in"/><arg type="u" name="fourcc" direction="in"/>
      <arg type="t" name="modifier" direction="in"/><arg type="b" name="y0_top" direction="in"/>
    </method>
    <method name="UpdateDMABUF">
      <arg type="i" name="x" direction="in"/><arg type="i" name="y" direction="in"/>
      <arg type="i" name="width" direction="in"/><arg type="i" name="height" direction="in"/>
    </method>
    <method name="Disable"/>
    <method name="MouseSet">
      <arg type="i" name="x" direction="in"/><arg type="i" name="y" direction="in"/>
      <arg type="i" name="on" direction="in"/>
    </method>
    <method name="CursorDefine">
      <arg type="i" name="width" direction="in"/><arg type="i" name="height" direction="in"/>
      <arg type="i" name="hot_x" direction="in"/><arg type="i" name="hot_y" direction="in"/>
      <arg type="ay" name="data" direction="in"/>
    </method>
    <property name="Interfaces" type="as" access="read"/>
  </interface>
  <interface name="org.qemu.Display1.Listener.Unix.Map">
    <method name="ScanoutMap">
      <arg type="h" name="handle" direction="in"/><arg type="u" name="offset" direction="in"/>
      <arg type="u" name="width" direction="in"/><arg type="u" name="height" direction="in"/>
      <arg type="u" name="stride" direction="in"/><arg type="u" name="pixman_format" direction="in"/>
    </method>
    <method name="UpdateMap">
      <arg type="i" name="x" direction="in"/><arg type="i" name="y" direction="in"/>
      <arg type="i" name="width" direction="in"/><arg type="i" name="height" direction="in"/>
    </method>
  </interface>
  <interface name="org.qemu.Display1.Listener.Unix.ScanoutDMABUF2">
    <method name="ScanoutDMABUF2">
      <arg type="ah" name="dmabuf" direction="in"/>
      <arg type="u" name="x" direction="in"/><arg type="u" name="y" direction="in"/>
      <arg type="u" name="width" direction="in"/><arg type="u" name="height" direction="in"/>
      <arg type="au" name="offset" direction="in"/><arg type="au" name="stride" direction="in"/>
      <arg type="u" name="num_planes" direction="in"/><arg type="u" name="fourcc" direction="in"/>
      <arg type="u" name="backing_width" direction="in"/><arg type="u" name="backing_height" direction="in"/>
      <arg type="t" name="modifier" direction="in"/><arg type="b" name="y0_top" direction="in"/>
    </method>
  </interface>
</node>)";

QString take(GError** e) {
    const QString s = *e ? QString::fromUtf8((*e)->message) : QStringLiteral("unknown error");
    g_clear_error(e);
    return s;
}

GDBusConnection* connectionFromFd(int fd, GError** error) {
    GSocket* socket = g_socket_new_from_fd(fd, error);
    if (!socket) {
        close(fd);
        return nullptr;
    }
    GSocketConnection* stream = g_socket_connection_factory_create_connection(socket);
    g_object_unref(socket);
    // Messages wait until the objects are there for them.
    GDBusConnection* c = g_dbus_connection_new_sync(
        G_IO_STREAM(stream), nullptr,
        GDBusConnectionFlags(G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
                             G_DBUS_CONNECTION_FLAGS_DELAY_MESSAGE_PROCESSING),
        nullptr, nullptr, error);
    g_object_unref(stream);
    return c;
}

}  // namespace

struct DisplayClient::Private {
    explicit Private(DisplayClient* client) : q(client) {}

    void run(int fd);
    QString setUp(int fd);
    void tearDown();
    void call(GDBusMethodInvocation* invocation, const char* method, GVariant* arguments);
    void scanoutPixels(GVariant* arguments);
    void updatePixels(GVariant* arguments);
    QString scanoutMap(GVariant* arguments, GUnixFDList* fds);
    QString scanoutDmaBuf(GVariant* arguments, GUnixFDList* fds);
    QString scanoutDmaBuf2(GVariant* arguments, GUnixFDList* fds);
    void setFrame(std::shared_ptr<const DmaBuf> dmabuf, std::shared_ptr<const Pixels> pixels);
    void contentChanged();
    void sendInput(const char* interface, const char* method, GVariant* arguments);

    DisplayClient* const q;
    std::thread thread;
    GMainContext* context = nullptr;
    GMainLoop* loop = nullptr;
    GDBusNodeInfo* listenerInfo = nullptr;
    GDBusConnection* listener = nullptr;
    QString closeReason;
    std::shared_ptr<Pixels> own;  // the copy that Update() changes

    mutable std::mutex mutex;  // everything below
    GDBusConnection* control = nullptr;
    Frame frame;
    QSize size;
    // UpdateDMABUF: QEMU waits for the answer.
    GDBusMethodInvocation* waiting = nullptr;
    quint64 waitingSerial = 0;
    std::atomic<bool> open{false};
};

DisplayClient::DisplayClient(QObject* parent) : QObject(parent), d(std::make_unique<Private>(this)) {}

DisplayClient::~DisplayClient() { close(); }

bool DisplayClient::isOpen() const { return d->open; }

void DisplayClient::open(int fd) {
    close();
    d->context = g_main_context_new();
    d->loop = g_main_loop_new(d->context, FALSE);
    d->thread = std::thread([this, fd] { d->run(fd); });
}

void DisplayClient::close() {
    if (!d->thread.joinable()) return;
    // Through the context: the loop may not run yet.
    g_main_context_invoke(
        d->context, [](gpointer loop) -> gboolean {
            g_main_loop_quit(static_cast<GMainLoop*>(loop));
            return G_SOURCE_REMOVE;
        },
        d->loop);
    d->thread.join();
    g_main_loop_unref(std::exchange(d->loop, nullptr));
    g_main_context_unref(std::exchange(d->context, nullptr));
}

Frame DisplayClient::frame() const {
    const std::lock_guard lock(d->mutex);
    return d->frame;
}

void DisplayClient::frameShown(quint64 serial) {
    GDBusMethodInvocation* answer = nullptr;
    {
        const std::lock_guard lock(d->mutex);
        if (d->waiting && serial >= d->waitingSerial) answer = std::exchange(d->waiting, nullptr);
    }
    if (answer) g_dbus_method_invocation_return_value(answer, nullptr);
}

void DisplayClient::touch(Touch kind, int slot, double x, double y) {
    d->sendInput("org.qemu.Display1.MultiTouch", "SendEvent",
                 g_variant_new("(utdd)", guint32(kind), guint64(slot), x, y));
}

void DisplayClient::key(int qnum, bool down) {
    d->sendInput("org.qemu.Display1.Keyboard", down ? "Press" : "Release", g_variant_new("(u)", guint32(qnum)));
}

void DisplayClient::Private::sendInput(const char* interface, const char* method, GVariant* arguments) {
    GDBusMessage* m = g_dbus_message_new_method_call(nullptr, kConsolePath, interface, method);
    g_dbus_message_set_body(m, arguments);
    g_dbus_message_set_flags(m, G_DBUS_MESSAGE_FLAGS_NO_REPLY_EXPECTED);
    {
        const std::lock_guard lock(mutex);
        if (control) g_dbus_connection_send_message(control, m, G_DBUS_SEND_MESSAGE_FLAGS_NONE, nullptr, nullptr);
    }
    g_object_unref(m);
}

// The thread

void DisplayClient::Private::run(int fd) {
    g_main_context_push_thread_default(context);
    closeReason = setUp(fd);
    if (closeReason.isEmpty()) {
        open = true;
        emit q->opened();
        g_main_loop_run(loop);
        open = false;
    }
    tearDown();
    emit q->closed(closeReason);
    g_main_context_pop_thread_default(context);
}

QString DisplayClient::Private::setUp(int fd) {
    GError* e = nullptr;
    GDBusConnection* c = connectionFromFd(fd, &e);
    if (!c) return take(&e);
    g_dbus_connection_start_message_processing(c);

    int s[2];
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, s) != 0) {
        g_object_unref(c);
        return QString::fromLocal8Bit(strerror(errno));
    }
    GUnixFDList* fds = g_unix_fd_list_new_from_array(&s[1], 1);  // takes s[1]
    GVariant* r = g_dbus_connection_call_with_unix_fd_list_sync(
        c, nullptr, kConsolePath, "org.qemu.Display1.Console", "RegisterListener", g_variant_new("(h)", 0), nullptr,
        G_DBUS_CALL_FLAGS_NONE, 10000, fds, nullptr, nullptr, &e);
    g_object_unref(fds);
    if (!r) {
        ::close(s[0]);
        g_object_unref(c);
        return take(&e);
    }
    g_variant_unref(r);

    listener = connectionFromFd(s[0], &e);
    if (!listener) {
        g_object_unref(c);
        return take(&e);
    }
    listenerInfo = g_dbus_node_info_new_for_xml(kListenerXml, &e);
    Q_ASSERT(listenerInfo);
    static const GDBusInterfaceVTable kTable = {
        [](GDBusConnection*, const gchar*, const gchar*, const gchar*, const gchar* method, GVariant* arguments,
           GDBusMethodInvocation* invocation, gpointer self) {
            static_cast<Private*>(self)->call(invocation, method, arguments);
        },
        [](GDBusConnection*, const gchar*, const gchar*, const gchar*, const gchar*, GError**,
           gpointer) -> GVariant* {
            const char* const names[] = {"org.qemu.Display1.Listener.Unix.Map",
                                         "org.qemu.Display1.Listener.Unix.ScanoutDMABUF2"};
            return g_variant_new_strv(names, G_N_ELEMENTS(names));
        },
        nullptr,
        {}};
    for (GDBusInterfaceInfo** i = listenerInfo->interfaces; *i; i++) {
        if (!g_dbus_connection_register_object(listener, kListenerPath, *i, &kTable, this, nullptr, &e)) {
            g_object_unref(c);
            return take(&e);
        }
    }
    for (GDBusConnection* connection : {c, listener}) {
        g_dbus_connection_set_exit_on_close(connection, FALSE);
        g_signal_connect(connection, "closed",
                         G_CALLBACK(+[](GDBusConnection*, gboolean, GError* error, gpointer self) {
                             auto* p = static_cast<Private*>(self);
                             if (error) p->closeReason = QString::fromUtf8(error->message);
                             g_main_loop_quit(p->loop);
                         }),
                         this);
    }
    {
        const std::lock_guard lock(mutex);
        control = c;
    }
    g_dbus_connection_start_message_processing(listener);
    return {};
}

void DisplayClient::Private::tearDown() {
    GDBusMethodInvocation* answer;
    GDBusConnection* c;
    {
        const std::lock_guard lock(mutex);
        answer = std::exchange(waiting, nullptr);
        c = std::exchange(control, nullptr);
        frame = {};
        frame.serial = ++waitingSerial;
        size = {};
    }
    if (answer) g_dbus_method_invocation_return_value(answer, nullptr);
    for (GDBusConnection* connection : {c, std::exchange(listener, nullptr)}) {
        if (!connection) continue;
        g_signal_handlers_disconnect_by_data(connection, this);
        g_dbus_connection_flush_sync(connection, nullptr, nullptr);
        g_dbus_connection_close_sync(connection, nullptr, nullptr);
        g_object_unref(connection);
    }
    if (listenerInfo) g_dbus_node_info_unref(std::exchange(listenerInfo, nullptr));
    own.reset();
    // Sources of timeouts and of the connections
    while (g_main_context_iteration(context, FALSE)) {
    }
}

void DisplayClient::Private::setFrame(std::shared_ptr<const DmaBuf> dmabuf, std::shared_ptr<const Pixels> pixels) {
    QSize before, now;
    {
        const std::lock_guard lock(mutex);
        before = size;
        frame.dmabuf = std::move(dmabuf);
        frame.pixels = std::move(pixels);
        frame.serial++;
        if (!frame.isNull()) frame.scanouts++;
        now = size = frame.size();
    }
    if (before != now) emit q->sizeChanged(now);
    emit q->frameChanged();
}

void DisplayClient::Private::contentChanged() {
    {
        const std::lock_guard lock(mutex);
        frame.serial++;
    }
    emit q->frameChanged();
}

void DisplayClient::Private::call(GDBusMethodInvocation* invocation, const char* method, GVariant* arguments) {
    GUnixFDList* fds = g_dbus_message_get_unix_fd_list(g_dbus_method_invocation_get_message(invocation));
    const auto is = [method](const char* name) { return strcmp(method, name) == 0; };
    QString error;
    if (is("UpdateDMABUF")) {
        GDBusMethodInvocation* old;
        quint64 serial;
        {
            const std::lock_guard lock(mutex);
            serial = ++frame.serial;
            waitingSerial = serial;
            old = std::exchange(waiting, invocation);
        }
        if (old) g_dbus_method_invocation_return_value(old, nullptr);
        struct Timeout {
            DisplayClient* client;
            quint64 serial;
        };
        GSource* t = g_timeout_source_new(kShowTimeoutMs);
        g_source_set_callback(
            t,
            [](gpointer data) -> gboolean {
                const auto* timeout = static_cast<Timeout*>(data);
                timeout->client->frameShown(timeout->serial);
                return G_SOURCE_REMOVE;
            },
            new Timeout{q, serial}, [](gpointer data) { delete static_cast<Timeout*>(data); });
        g_source_attach(t, context);
        g_source_unref(t);
        emit q->frameChanged();
        return;
    }
    if (is("UpdateMap")) {
        contentChanged();
    } else if (is("Update")) {
        updatePixels(arguments);
    } else if (is("Scanout")) {
        scanoutPixels(arguments);
    } else if (is("ScanoutMap")) {
        error = scanoutMap(arguments, fds);
    } else if (is("ScanoutDMABUF2")) {
        error = scanoutDmaBuf2(arguments, fds);
    } else if (is("ScanoutDMABUF")) {
        error = scanoutDmaBuf(arguments, fds);
    } else if (is("Disable")) {
        setFrame(nullptr, nullptr);
    }
    // MouseSet and CursorDefine: Android has no mouse here.
    if (error.isEmpty())
        g_dbus_method_invocation_return_value(invocation, nullptr);
    else
        g_dbus_method_invocation_return_dbus_error(invocation, "org.qemu.Display1.Error.Failed",
                                                   error.toUtf8().constData());
}

void DisplayClient::Private::scanoutPixels(GVariant* arguments) {
    guint32 width, height, stride, format;
    GVariant* data;
    g_variant_get(arguments, "(uuuu@ay)", &width, &height, &stride, &format, &data);
    gsize n;
    const auto* bytes = static_cast<const char*>(g_variant_get_fixed_array(data, &n, 1));
    const QImage::Format f = imageFormat(format);
    if (f != QImage::Format_Invalid && guint64(stride) * height <= n) {
        own = std::make_shared<Pixels>();
        own->copy = QByteArray(bytes, qsizetype(guint64(stride) * height));
        own->image = QImage(reinterpret_cast<uchar*>(own->copy.data()), int(width), int(height), stride, f);
        setFrame(nullptr, own);
    }
    g_variant_unref(data);
}

void DisplayClient::Private::updatePixels(GVariant* arguments) {
    gint32 x, y, width, height;
    guint32 stride, format;
    GVariant* data;
    g_variant_get(arguments, "(iiiiuu@ay)", &x, &y, &width, &height, &stride, &format, &data);
    gsize n;
    const auto* bytes = static_cast<const uchar*>(g_variant_get_fixed_array(data, &n, 1));
    const QImage::Format f = imageFormat(format);
    if (own && f == own->image.format() && own->image.rect().contains(QRect(x, y, width, height)) &&
        guint64(stride) * guint64(height) <= n) {
        // A reader may have the picture now and then see half of the change; the next one is whole.
        const int pixel = own->image.depth() / 8;
        for (int row = 0; row < height; row++)
            memcpy(own->image.scanLine(y + row) + x * pixel, bytes + gsize(stride) * row, size_t(width * pixel));
        contentChanged();
    }
    g_variant_unref(data);
}

QString DisplayClient::Private::scanoutMap(GVariant* arguments, GUnixFDList* fds) {
    gint32 handle;
    guint32 offset, width, height, stride, format;
    g_variant_get(arguments, "(huuuuu)", &handle, &offset, &width, &height, &stride, &format);
    const QImage::Format f = imageFormat(format);
    if (f == QImage::Format_Invalid) return QStringLiteral("unknown pixel format");
    GError* e = nullptr;
    const int fd = fds ? g_unix_fd_list_get(fds, handle, &e) : -1;
    if (fd < 0) return e ? take(&e) : QStringLiteral("no file descriptor");
    auto p = std::make_shared<Pixels>();
    // Only multiples of the page size can be mapped, so from the start.
    p->mapSize = size_t(offset) + size_t(stride) * height;
    p->map = mmap(nullptr, p->mapSize, PROT_READ, MAP_SHARED, fd, 0);
    ::close(fd);
    if (p->map == MAP_FAILED) {
        p->map = nullptr;
        return QString::fromLocal8Bit(strerror(errno));
    }
    p->image = QImage(static_cast<const uchar*>(p->map) + offset, int(width), int(height), stride, f);
    own.reset();
    setFrame(nullptr, p);
    return {};
}

QString DisplayClient::Private::scanoutDmaBuf(GVariant* arguments, GUnixFDList* fds) {
    gint32 handle;
    guint32 width, height, stride, fourcc;
    guint64 modifier;
    gboolean y0Top;
    g_variant_get(arguments, "(huuuutb)", &handle, &width, &height, &stride, &fourcc, &modifier, &y0Top);
    GError* e = nullptr;
    auto b = std::make_shared<DmaBuf>();
    b->fd[0] = fds ? g_unix_fd_list_get(fds, handle, &e) : -1;
    if (b->fd[0] < 0) return e ? take(&e) : QStringLiteral("no file descriptor");
    b->planes = 1;
    b->stride[0] = stride;
    b->fourcc = fourcc;
    b->modifier = modifier;
    b->backing = QSize(int(width), int(height));
    b->visible = QRect(QPoint(), b->backing);
    b->y0Top = y0Top;
    own.reset();
    setFrame(b, nullptr);
    return {};
}

QString DisplayClient::Private::scanoutDmaBuf2(GVariant* arguments, GUnixFDList* fds) {
    GVariant *handles, *offsets, *strides;
    guint32 x, y, width, height, planes, fourcc, backingWidth, backingHeight;
    guint64 modifier;
    gboolean y0Top;
    g_variant_get(arguments, "(@ahuuuu@au@auuuuutb)", &handles, &x, &y, &width, &height, &offsets, &strides,
                  &planes, &fourcc, &backingWidth, &backingHeight, &modifier, &y0Top);
    QString error;
    auto b = std::make_shared<DmaBuf>();
    gsize nOffsets, nStrides;
    const auto* offset = static_cast<const guint32*>(g_variant_get_fixed_array(offsets, &nOffsets, 4));
    const auto* stride = static_cast<const guint32*>(g_variant_get_fixed_array(strides, &nStrides, 4));
    const gsize nHandles = g_variant_n_children(handles);
    if (planes < 1 || planes > DmaBuf::kMaxPlanes || nOffsets < planes || nStrides < planes || nHandles < 1 || !fds) {
        error = QStringLiteral("bad planes");
    } else {
        for (guint32 i = 0; i < planes && error.isEmpty(); i++) {
            // All planes can be in one buffer.
            gint32 handle;
            g_variant_get_child(handles, qMin<gsize>(i, nHandles - 1), "h", &handle);
            GError* e = nullptr;
            b->fd[i] = g_unix_fd_list_get(fds, handle, &e);
            if (b->fd[i] < 0) error = take(&e);
            b->offset[i] = offset[i];
            b->stride[i] = stride[i];
        }
        b->planes = int(planes);
        b->fourcc = fourcc;
        b->modifier = modifier;
        b->backing = QSize(int(backingWidth), int(backingHeight));
        b->visible = QRect(int(x), int(y), int(width), int(height));
        b->y0Top = y0Top;
        if (!QRect(QPoint(), b->backing).contains(b->visible)) error = QStringLiteral("bad size");
    }
    g_variant_unref(handles);
    g_variant_unref(offsets);
    g_variant_unref(strides);
    if (!error.isEmpty()) return error;
    own.reset();
    setFrame(b, nullptr);
    return {};
}

}  // namespace avm
