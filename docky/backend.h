#pragma once

#include "capture.h"

#include <QIcon>
#include <QList>
#include <QObject>

struct Window {
    quintptr id = 0;
    QString appId;
    QString title;
    QIcon icon;
    bool active = false;
    bool minimized = false;
    bool onDesktop = true;
};

class Backend : public QObject
{
    Q_OBJECT
public:
    using QObject::QObject;
    static Backend *create(QObject *parent);

    virtual QList<Window> windows() const = 0;
    virtual void activate(quintptr id) = 0;
    virtual void minimize(quintptr id) = 0;
    virtual void close(quintptr id) = 0;
    virtual void capture(const Window &window, CaptureCallback done) = 0;

signals:
    void changed();
};
