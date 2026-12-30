#include "capture.h"
#include "qwayland-ext-foreign-toplevel-list-v1.h"
#include "qwayland-ext-image-capture-source-v1.h"
#include "qwayland-ext-image-copy-capture-v1.h"

#include <QGuiApplication>
#include <QWaylandClientExtensionTemplate>
#include <cstring>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>

struct Handle : QtWayland::ext_foreign_toplevel_handle_v1 {
    using QtWayland::ext_foreign_toplevel_handle_v1::ext_foreign_toplevel_handle_v1;
    ~Handle() override { destroy(); }
    QString appId, title;
    std::function<void()> closed;
    void ext_foreign_toplevel_handle_v1_app_id(const QString &value) override { appId = value; }
    void ext_foreign_toplevel_handle_v1_title(const QString &value) override { title = value; }
    void ext_foreign_toplevel_handle_v1_closed() override { closed(); }
};

struct List : QWaylandClientExtensionTemplate<List>, QtWayland::ext_foreign_toplevel_list_v1 {
    List() : QWaylandClientExtensionTemplate(1) { initialize(); }
    QList<Handle *> handles;
    void ext_foreign_toplevel_list_v1_toplevel(struct ::ext_foreign_toplevel_handle_v1 *object) override
    {
        auto *handle = new Handle(object);
        handle->closed = [this, handle] {
            handles.removeOne(handle);
            delete handle;
        };
        handles.append(handle);
    }
};

struct Sources : QWaylandClientExtensionTemplate<Sources>,
                 QtWayland::ext_foreign_toplevel_image_capture_source_manager_v1 {
    Sources() : QWaylandClientExtensionTemplate(1) { initialize(); }
};

struct Copier : QWaylandClientExtensionTemplate<Copier>, QtWayland::ext_image_copy_capture_manager_v1 {
    Copier() : QWaylandClientExtensionTemplate(1) { initialize(); }
};

class Session : public QtWayland::ext_image_copy_capture_session_v1
{
    struct Frame : QtWayland::ext_image_copy_capture_frame_v1 {
        Frame(struct ::ext_image_copy_capture_frame_v1 *object, Session *session)
            : QtWayland::ext_image_copy_capture_frame_v1(object), session(session) {}
        Session *session;
        void ext_image_copy_capture_frame_v1_ready() override { session->finish(true); }
        void ext_image_copy_capture_frame_v1_failed(uint32_t) override { session->finish(false); }
    };

public:
    Session(struct ::ext_image_copy_capture_session_v1 *object, wl_shm *shm, CaptureCallback done)
        : QtWayland::ext_image_copy_capture_session_v1(object), shm(shm), done(std::move(done)) {}

protected:
    void ext_image_copy_capture_session_v1_buffer_size(uint32_t w, uint32_t h) override { size = QSize(w, h); }
    void ext_image_copy_capture_session_v1_shm_format(uint32_t value) override
    {
        const bool known = value == WL_SHM_FORMAT_ARGB8888 || value == WL_SHM_FORMAT_XRGB8888
            || value == WL_SHM_FORMAT_ABGR8888 || value == WL_SHM_FORMAT_XBGR8888;
        if (known)
            format = int(value);
    }
    void ext_image_copy_capture_session_v1_stopped() override { finish(false); }
    void ext_image_copy_capture_session_v1_done() override
    {
        if (frame)
            return;
        bytes = size_t(size.width()) * size.height() * 4;
        const int fd = memfd_create("docky", MFD_CLOEXEC);
        if (format < 0 || !bytes || fd < 0 || ftruncate(fd, bytes) < 0) {
            if (fd >= 0)
                ::close(fd);
            finish(false);
            return;
        }
        data = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        wl_shm_pool *pool = wl_shm_create_pool(shm, fd, bytes);
        buffer = wl_shm_pool_create_buffer(pool, 0, size.width(), size.height(), size.width() * 4, format);
        wl_shm_pool_destroy(pool);
        ::close(fd);
        frame = new Frame(create_frame(), this);
        frame->attach_buffer(buffer);
        frame->damage_buffer(0, 0, size.width(), size.height());
        frame->capture();
    }

private:
    void finish(bool ok)
    {
        if (ok && data != MAP_FAILED) {
            const bool bgr = format == int(WL_SHM_FORMAT_ABGR8888) || format == int(WL_SHM_FORMAT_XBGR8888);
            const QImage image(static_cast<const uchar *>(data), size.width(), size.height(),
                               size.width() * 4, bgr ? QImage::Format_RGBX8888 : QImage::Format_RGB32);
            done(image.copy());
        }
        if (frame) {
            frame->destroy();
            delete frame;
        }
        if (buffer)
            wl_buffer_destroy(buffer);
        if (data != MAP_FAILED)
            munmap(data, bytes);
        destroy();
        delete this;
    }

    wl_shm *shm;
    CaptureCallback done;
    Frame *frame = nullptr;
    wl_buffer *buffer = nullptr;
    void *data = MAP_FAILED;
    size_t bytes = 0;
    QSize size;
    int format = -1;
};

struct WaylandCapture::Private {
    List list;
    Sources sources;
    Copier copier;
    wl_registry *registry = nullptr;
    wl_shm *shm = nullptr;
};

static void global(void *data, wl_registry *registry, uint32_t name, const char *interface, uint32_t)
{
    if (!std::strcmp(interface, wl_shm_interface.name))
        *static_cast<wl_shm **>(data) = static_cast<wl_shm *>(wl_registry_bind(registry, name, &wl_shm_interface, 1));
}

static void removed(void *, wl_registry *, uint32_t) {}

static const wl_registry_listener listener = {global, removed};

WaylandCapture::WaylandCapture() : d(new Private)
{
    if (auto *app = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>()) {
        d->registry = wl_display_get_registry(app->display());
        wl_registry_add_listener(d->registry, &listener, &d->shm);
    }
}

WaylandCapture::~WaylandCapture()
{
    qDeleteAll(d->list.handles);
    if (d->shm)
        wl_shm_destroy(d->shm);
    if (d->registry)
        wl_registry_destroy(d->registry);
    delete d;
}

void WaylandCapture::capture(const QString &appId, const QString &title, int nth, CaptureCallback done)
{
    if (!d->shm || !d->sources.isActive() || !d->copier.isActive())
        return;
    for (Handle *handle : std::as_const(d->list.handles)) {
        // Windows may share both names: skip the ones before the wanted one.
        if (handle->appId != appId || handle->title != title || nth-- > 0)
            continue;
        auto *source = d->sources.create_source(handle->object());
        new Session(d->copier.create_session(source, 0), d->shm, std::move(done));
        ext_image_capture_source_v1_destroy(source);
        return;
    }
}
