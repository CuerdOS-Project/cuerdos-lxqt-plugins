#include "player.h"
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusObjectPath>
#include <QDBusPendingReply>

static const QString path = "/org/mpris/MediaPlayer2";
static const QString root = "org.mpris.MediaPlayer2";
static const QString iface = "org.mpris.MediaPlayer2.Player";
static const QString props = "org.freedesktop.DBus.Properties";

Player::Player(const QString &service, QObject *parent) : QObject(parent), mService(service)
{
    auto bus = QDBusConnection::sessionBus();
    bus.connect(service, path, props, "PropertiesChanged", this, SLOT(refresh()));
    bus.connect(service, path, iface, "Seeked", this, SLOT(seeked(qlonglong)));
    fetch(root);
    refresh();
}

void Player::refresh()
{
    fetch(iface);
}

void Player::fetch(const QString &interface)
{
    auto message = QDBusMessage::createMethodCall(mService, path, props, "GetAll");
    message << interface;
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        const QDBusPendingReply<QVariantMap> reply = *watcher;
        watcher->deleteLater();
        if (!reply.isValid())
            return;
        const QVariantMap map = reply.value();
        const QString oldTitle = title();
        for (auto it = map.begin(); it != map.end(); ++it)
            mProps.insert(it.key(), it.value());
        if (map.contains("Position"))
            mPosition = map.value("Position").toLongLong();
        else if (title() != oldTitle)
            mPosition = 0;
        emit changed();
    });
}

// MPRIS does not signal position changes, so it has to be asked for.
void Player::pollPosition()
{
    auto message = QDBusMessage::createMethodCall(mService, path, props, "Get");
    message << iface << "Position";
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        const QDBusPendingReply<QDBusVariant> reply = *watcher;
        watcher->deleteLater();
        if (reply.isValid())
            seeked(reply.value().variant().toLongLong());
    });
}

void Player::seeked(qlonglong us)
{
    mPosition = us;
    emit changed();
}

QVariantMap Player::metadata() const
{
    const QVariant v = mProps.value("Metadata");
    if (v.userType() == qMetaTypeId<QDBusArgument>())
        return qdbus_cast<QVariantMap>(v.value<QDBusArgument>());
    return v.toMap();
}

QString Player::title() const
{
    return metadata().value("xesam:title").toString();
}

QString Player::artist() const
{
    return metadata().value("xesam:artist").toStringList().join(", ");
}

void Player::call(const QString &method)
{
    QDBusConnection::sessionBus().asyncCall(QDBusMessage::createMethodCall(mService, path, iface, method));
}

void Player::set(const QString &property, const QVariant &v)
{
    auto message = QDBusMessage::createMethodCall(mService, path, props, "Set");
    message << iface << property << QVariant::fromValue(QDBusVariant(v));
    QDBusConnection::sessionBus().asyncCall(message);
}

void Player::raise()
{
    QDBusConnection::sessionBus().asyncCall(QDBusMessage::createMethodCall(mService, path, root, "Raise"));
}

void Player::seekTo(qint64 us)
{
    const QVariant v = metadata().value("mpris:trackid");
    QString track = v.userType() == qMetaTypeId<QDBusObjectPath>() ? v.value<QDBusObjectPath>().path()
                                                                   : v.toString();
    auto message = QDBusMessage::createMethodCall(mService, path, iface, "SetPosition");
    if (track.startsWith('/'))
        message << QVariant::fromValue(QDBusObjectPath(track)) << qlonglong(us);
    else { // no usable track id: relative seek instead
        message = QDBusMessage::createMethodCall(mService, path, iface, "Seek");
        message << qlonglong(us - mPosition);
    }
    QDBusConnection::sessionBus().asyncCall(message);
    seeked(us);
}
