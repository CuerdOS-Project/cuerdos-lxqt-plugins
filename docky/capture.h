#pragma once

#include <QImage>
#include <functional>

using CaptureCallback = std::function<void(const QImage &)>;

class WaylandCapture
{
public:
    WaylandCapture();
    ~WaylandCapture();
    void capture(const QString &appId, const QString &title, int nth, CaptureCallback done);

private:
    struct Private;
    Private *d;
};
