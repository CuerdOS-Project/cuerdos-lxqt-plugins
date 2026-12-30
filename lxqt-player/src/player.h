#pragma once
#include <QDBusMessage>
#include <QObject>
#include <QVariantMap>

// One MPRIS player on the session bus.
class Player : public QObject {
    Q_OBJECT
public:
    Player(const QString &service, QObject *parent);
    QString service() const { return mService; }
    QVariant value(const QString &key) const { return mProps.value(key); }
    QVariantMap metadata() const;
    QString title() const;
    QString artist() const;
    void raise();
    QString identity() const { return value("Identity").toString(); }
    QString desktopEntry() const { return value("DesktopEntry").toString(); }
    bool playing() const { return value("PlaybackStatus").toString() == "Playing"; }
    qint64 length() const { return metadata().value("mpris:length").toLongLong(); } // microseconds
    qint64 position() const { return mPosition; }
    void call(const QString &method); // PlayPause, Next, Previous
    void set(const QString &property, const QVariant &v);
    void seekTo(qint64 us);
    void pollPosition();
signals:
    void changed();
private slots:
    void refresh();
    void seeked(qlonglong us);
private:
    void fetch(const QString &interface);
    QString mService;
    QVariantMap mProps;
    qint64 mPosition = 0;
};
