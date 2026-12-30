#include "backend.h"
#include "qwayland-wlr-foreign-toplevel-management-unstable-v1.h"

#include <KWindowInfo>
#include <KWindowSystem>
#include <KX11Extras>
#include <NETWM>
#include <QGuiApplication>
#include <QWaylandClientExtensionTemplate>
#include <QSet>
#include <xcb/composite.h>

class X11Backend : public Backend
{
public:
    explicit X11Backend(QObject *parent) : Backend(parent)
    {
        if (auto *x11 = qGuiApp->nativeInterface<QNativeInterface::QX11Application>())
            free(xcb_composite_query_version_reply(
                x11->connection(), xcb_composite_query_version(x11->connection(), 0, 4), nullptr));
        auto *x = KX11Extras::self();
        connect(x, &KX11Extras::windowAdded, this, &Backend::changed);
        connect(x, &KX11Extras::windowRemoved, this, [this](WId id) {
            icons.remove(id);
            emit changed();
        });
        connect(x, &KX11Extras::activeWindowChanged, this, &Backend::changed);
        connect(x, &KX11Extras::windowChanged, this,
                [this](WId id, NET::Properties p, NET::Properties2 p2) {
            if (p & NET::WMIcon)
                icons.remove(id);
            if ((p & (NET::WMState | NET::XAWMState | NET::WMName | NET::WMVisibleName | NET::WMDesktop
                      | NET::WMWindowType | NET::WMIcon)) || (p2 & NET::WM2WindowClass))
                emit changed();
        });
        connect(x, &KX11Extras::currentDesktopChanged, this, &Backend::changed);
    }

    QList<Window> windows() const override
    {
        QList<Window> list;
        const auto ids = KX11Extras::windows();
        for (WId id : ids) {
            KWindowInfo info(id, NET::WMState | NET::XAWMState | NET::WMWindowType | NET::WMVisibleName | NET::WMDesktop,
                             NET::WM2WindowClass);
            const auto type = info.windowType(NET::AllTypesMask);
            if (info.hasState(NET::SkipTaskbar)
                || (type != NET::Normal && type != NET::Dialog && type != NET::Unknown))
                continue;
            auto icon = icons.find(id);
            if (icon == icons.end())
                icon = icons.insert(id, QIcon(KX11Extras::icon(id, 64, 64, true)));
            list.append({quintptr(id), QString::fromUtf8(info.windowClassClass()), info.visibleName(),
                         *icon,
                         KX11Extras::activeWindow() == id, info.isMinimized(),
                         info.isOnCurrentDesktop()});
        }
        return list;
    }

    void activate(quintptr id) override { KX11Extras::forceActiveWindow(WId(id)); }
    void minimize(quintptr id) override { KX11Extras::minimizeWindow(WId(id)); }

    void close(quintptr id) override
    {
        if (auto *x11 = qGuiApp->nativeInterface<QNativeInterface::QX11Application>())
            NETRootInfo(x11->connection(), NET::CloseWindow).closeWindowRequest(xcb_window_t(id));
    }

    void capture(const Window &window, CaptureCallback done) override
    {
        auto *x11 = qGuiApp->nativeInterface<QNativeInterface::QX11Application>();
        if (!x11)
            return;
        xcb_connection_t *c = x11->connection();
        const auto id = xcb_window_t(window.id);
        if (!redirected.contains(id)) {
            free(xcb_request_check(c, xcb_composite_redirect_window_checked(c, id, XCB_COMPOSITE_REDIRECT_AUTOMATIC)));
            redirected.insert(id);
        }
        const xcb_pixmap_t pixmap = xcb_generate_id(c);
        if (auto *error = xcb_request_check(c, xcb_composite_name_window_pixmap_checked(c, id, pixmap))) {
            free(error);
            return;
        }
        if (auto *geo = xcb_get_geometry_reply(c, xcb_get_geometry(c, pixmap), nullptr)) {
            auto *reply = xcb_get_image_reply(c, xcb_get_image(c, XCB_IMAGE_FORMAT_Z_PIXMAP, pixmap, 0, 0,
                                                               geo->width, geo->height, ~0u), nullptr);
            if (reply && xcb_get_image_data_length(reply) >= geo->width * geo->height * 4)
                done(QImage(xcb_get_image_data(reply), geo->width, geo->height,
                            geo->width * 4, QImage::Format_RGB32).copy());
            free(reply);
            free(geo);
        }
        xcb_free_pixmap(c, pixmap);
    }

private:
    QSet<xcb_window_t> redirected;
    mutable QHash<WId, QIcon> icons;
};

class Toplevel : public QtWayland::zwlr_foreign_toplevel_handle_v1
{
public:
    Toplevel(struct ::zwlr_foreign_toplevel_handle_v1 *handle, Backend *backend)
        : QtWayland::zwlr_foreign_toplevel_handle_v1(handle), backend(backend) {}
    ~Toplevel() override { destroy(); }

    Window data;
    bool ready = false;
    std::function<void(Toplevel *)> onClosed;

protected:
    void zwlr_foreign_toplevel_handle_v1_title(const QString &title) override { data.title = title; }
    void zwlr_foreign_toplevel_handle_v1_app_id(const QString &appId) override { data.appId = appId; }
    void zwlr_foreign_toplevel_handle_v1_state(wl_array *states) override
    {
        data.active = data.minimized = false;
        const auto *begin = static_cast<const uint32_t *>(states->data);
        for (size_t i = 0; i < states->size / sizeof(uint32_t); ++i) {
            data.active |= begin[i] == state_activated;
            data.minimized |= begin[i] == state_minimized;
        }
    }
    void zwlr_foreign_toplevel_handle_v1_done() override
    {
        ready = true;
        emit backend->changed();
    }
    void zwlr_foreign_toplevel_handle_v1_closed() override { onClosed(this); }

private:
    Backend *backend;
};

class Manager : public QWaylandClientExtensionTemplate<Manager>,
                public QtWayland::zwlr_foreign_toplevel_manager_v1
{
public:
    explicit Manager(Backend *backend) : QWaylandClientExtensionTemplate(3), backend(backend)
    {
        initialize();
    }

    ~Manager() override
    {
        qDeleteAll(toplevels);
        if (isActive()) {
            stop();
            zwlr_foreign_toplevel_manager_v1_destroy(object());
        }
    }

    QList<Toplevel *> toplevels;

protected:
    void zwlr_foreign_toplevel_manager_v1_toplevel(struct ::zwlr_foreign_toplevel_handle_v1 *handle) override
    {
        auto *toplevel = new Toplevel(handle, backend);
        toplevel->data.id = quintptr(toplevel);
        toplevel->onClosed = [this](Toplevel *t) {
            toplevels.removeOne(t);
            delete t;
            emit backend->changed();
        };
        toplevels.append(toplevel);
    }

private:
    Backend *backend;
};

class WlrBackend : public Backend
{
public:
    explicit WlrBackend(QObject *parent) : Backend(parent), manager(this) {}

    QList<Window> windows() const override
    {
        QList<Window> list;
        for (const auto *t : manager.toplevels)
            if (t->ready)
                list.append(t->data);
        return list;
    }

    void activate(quintptr id) override
    {
        auto *app = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
        if (auto *t = find(id); t && app) {
            t->unset_minimized();
            t->activate(app->seat());
        }
    }
    void minimize(quintptr id) override { if (auto *t = find(id)) t->set_minimized(); }
    void close(quintptr id) override { if (auto *t = find(id)) t->close(); }
    void capture(const Window &window, CaptureCallback done) override
    {
        int nth = 0;
        for (const auto *t : manager.toplevels) {
            if (t->data.id == window.id)
                break;
            nth += t->data.appId == window.appId && t->data.title == window.title;
        }
        previews.capture(window.appId, window.title, nth, std::move(done));
    }

private:
    Toplevel *find(quintptr id) const
    {
        for (auto *t : manager.toplevels)
            if (t->data.id == id)
                return t;
        return nullptr;
    }

    Manager manager;
    WaylandCapture previews;
};

Backend *Backend::create(QObject *parent)
{
    if (KWindowSystem::isPlatformWayland())
        return new WlrBackend(parent);
    return new X11Backend(parent);
}
