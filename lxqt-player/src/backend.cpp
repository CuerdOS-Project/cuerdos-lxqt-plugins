#include "backend.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStandardPaths>

static QProcessEnvironment cLocale()
{
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("LC_ALL", "C.UTF-8");
    return env;
}

static QString kind(Stream::Type t)
{
    return t == Stream::Sink ? "sink" : t == Stream::Source ? "source" : "sink-input";
}

Backend::Backend(QObject *parent) : QObject(parent)
{
    if (!QStandardPaths::findExecutable("pactl").isEmpty()) {
        QProcess probe;
        probe.start("pactl", {"info"});
        mPulse = probe.waitForFinished(1500) && probe.exitCode() == 0;
    }
    mDebounce.setSingleShot(true);
    mDebounce.setInterval(80);
    connect(&mDebounce, &QTimer::timeout, this, &Backend::refresh);
    if (mPulse) {
        mMonitor.setProcessEnvironment(cLocale());
        connect(&mMonitor, &QProcess::readyReadStandardOutput, this, [this] {
            const QByteArray out = mMonitor.readAllStandardOutput();
            if (out.contains("sink") || out.contains("source") || out.contains("server"))
                if (!mDebounce.isActive())
                    mDebounce.start();
        });
        connect(&mMonitor, &QProcess::finished, this, [this] {
            QTimer::singleShot(2000, this, [this] {
                mMonitor.start("pactl", {"subscribe"});
                refresh();
            });
        });
        mMonitor.start("pactl", {"subscribe"});
    } else {
        connect(&mPoll, &QTimer::timeout, this, &Backend::refresh);
        mPoll.start(2000);
    }
    refresh();
}

Backend::~Backend()
{
    mMonitor.disconnect(this);
    mMonitor.kill();
    mMonitor.waitForFinished(500);
}

void Backend::run(const QString &program, const QStringList &args, std::function<void(QByteArray)> done)
{
    auto *p = new QProcess(this);
    p->setProcessEnvironment(cLocale());
    connect(p, &QProcess::finished, this, [p, done] {
        if (done)
            done(p->readAllStandardOutput());
        p->deleteLater();
    });
    connect(p, &QProcess::errorOccurred, p, [p](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart)
            p->deleteLater();
    });
    p->start(program, args);
}

void Backend::refresh()
{
    if (mPulse) {
        const int generation = ++mGeneration;
        for (auto &list : mNext)
            list.clear();
        mPending = 3;
        for (auto type : {Stream::Sink, Stream::Source, Stream::App})
            listPulse(type, generation);
        return;
    }
    run("amixer", {"-M", "sget", "Master"}, [this](const QByteArray &out) {
        const auto m = QRegularExpression("\\[(\\d+)%\\](?:.*\\[(on|off)\\])?").match(QString::fromUtf8(out));
        mStreams.clear();
        if (m.hasMatch())
            mStreams.append({Stream::Sink, "Master", "ALSA Master", m.captured(1).toInt(),
                             m.captured(2) == "off", true});
        emit changed();
    });
}

void Backend::listPulse(Stream::Type type, int generation)
{
    auto list = [this, type, generation](const QString &def) {
        run("pactl", {"-f", "json", "list", kind(type) + "s"}, [=](const QByteArray &json) {
            if (generation != mGeneration)
                return;
            parsePulse(type, json, def);
            if (--mPending == 0) {
                // fixed order, whichever command answered first
                mStreams = mNext[Stream::Sink] + mNext[Stream::Source] + mNext[Stream::App];
                // If one port of a card has a short name, shorten its siblings too.
                QStringList cards;
                for (const auto &s : mStreams)
                    if (s.shortName != s.name)
                        cards << s.name.chopped(s.shortName.size());
                for (auto &s : mStreams)
                    for (const auto &card : cards)
                        if (s.type != Stream::App && s.shortName == s.name && s.name.startsWith(card))
                            s.shortName = s.name.mid(card.size());
                for (auto &s : mStreams)
                    s.volume = mWanted.value(s.key(), s.volume);
                emit changed();
            }
        });
    };
    if (type == Stream::App)
        list({});
    else
        run("pactl", {"get-default-" + kind(type)}, [list](const QByteArray &out) {
            list(QString::fromUtf8(out).trimmed());
        });
}

void Backend::parsePulse(Stream::Type type, const QByteArray &json, const QString &def)
{
    const QJsonArray items = QJsonDocument::fromJson(json).array();
    for (const auto &value : items) {
        const QJsonObject o = value.toObject();
        const QString node = o["name"].toString();
        if (type == Stream::Source && node.endsWith(".monitor"))
            continue;
        const QJsonObject channels = o["volume"].toObject();
        int sum = 0;
        for (const auto &c : channels)
            sum += c.toObject()["value_percent"].toString().remove('%').trimmed().toInt();
        Stream s{type, node, o["description"].toString(),
                 channels.isEmpty() ? 0 : qRound(double(sum) / channels.size()),
                 o["mute"].toBool(), type != Stream::App && node == def};
        if (type == Stream::App) {
            const QJsonObject props = o["properties"].toObject();
            s.id = QString::number(o["index"].toInt());
            s.name = props["application.name"].toString(props["media.name"].toString(s.id));
        }
        const QString profile = o["properties"].toObject()["device.profile.description"].toString();
        s.shortName = type != Stream::App && !profile.isEmpty() && s.name.endsWith(profile) ? profile : s.name;
        const QString active = o["active_port"].toString();
        for (const auto &port : o["ports"].toArray())
            if (port.toObject()["name"].toString() == active)
                s.available = port.toObject()["availability"].toString() != "not available";
        mNext[type].append(s);
    }
}

Stream Backend::master() const
{
    for (const auto &s : mStreams)
        if (s.type == Stream::Sink && s.isDefault)
            return s;
    return {Stream::Sink, {}, {}, 0, true, false};
}

void Backend::setVolume(const Stream &s, int value)
{
    value = qBound(0, value, 150); // the UI enforces the user's own limit
    for (auto &stream : mStreams)
        if (stream.key() == s.key())
            stream.volume = value; // so fast wheel steps add up
    mWanted[s.key()] = value;
    if (!mSending.contains(s.key()))
        sendVolume(s);
    emit changed();
}

// One command at a time per stream, so an older value can never land last.
void Backend::sendVolume(const Stream &s)
{
    const QString key = s.key();
    const int value = mWanted.value(key);
    const QString percent = QString::number(value) + "%";
    mSending.insert(key);
    auto done = [this, s, key, value](const QByteArray &) {
        mSending.remove(key);
        if (mWanted.value(key) != value) {
            sendVolume(s);
        } else {
            mWanted.remove(key);
            refresh();
        }
    };
    if (mPulse)
        run("pactl", {"set-" + kind(s.type) + "-volume", s.id, percent}, done);
    else
        run("amixer", {"-q", "-M", "sset", "Master", percent}, done);
}

void Backend::setMuted(const Stream &s, bool muted)
{
    if (mPulse)
        run("pactl", {"set-" + kind(s.type) + "-mute", s.id, muted ? "1" : "0"});
    else
        run("amixer", {"-q", "sset", "Master", muted ? "mute" : "unmute"},
            [this](const QByteArray &) { refresh(); });
}

void Backend::setDefault(const Stream &s)
{
    if (mPulse && s.type != Stream::App)
        run("pactl", {"set-default-" + kind(s.type), s.id});
}
