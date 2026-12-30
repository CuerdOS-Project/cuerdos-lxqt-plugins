#pragma once
#include <QHash>
#include <QObject>
#include <QSet>
#include <QProcess>
#include <QTimer>
#include <functional>

struct Stream {
    enum Type { Sink, Source, App };
    Type type;
    QString id, name;
    int volume = 0;
    bool muted = false, isDefault = false;
    QString shortName;
    bool available = true;
    QString key() const { return QString::number(type) + ':' + id; }
};

class Backend : public QObject {
    Q_OBJECT
public:
    explicit Backend(QObject *parent = nullptr);
    ~Backend() override;
    const QList<Stream> &streams() const { return mStreams; }
    Stream master() const;
    void setVolume(const Stream &s, int value);
    void setMuted(const Stream &s, bool muted);
    void setDefault(const Stream &s);
    void refresh();
signals:
    void changed();
private:
    void run(const QString &program, const QStringList &args, std::function<void(QByteArray)> done = {});
    void parsePulse(Stream::Type type, const QByteArray &json, const QString &def);
    void listPulse(Stream::Type type, int generation);
    bool mPulse = false;
    int mGeneration = 0, mPending = 0;
    void sendVolume(const Stream &s);
    QList<Stream> mStreams, mNext[3];
    QHash<QString, int> mWanted; // latest requested volume per stream
    QSet<QString> mSending;      // streams with a volume command running
    QProcess mMonitor;
    QTimer mDebounce, mPoll;
};
