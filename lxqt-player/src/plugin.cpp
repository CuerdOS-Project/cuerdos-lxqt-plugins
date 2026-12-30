#include "plugin.h"
#include <pluginsettings.h>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QLineEdit>
#include <QMouseEvent>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QNetworkReply>
#include <QPainter>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStyle>
#include <QStyleOption>
#include <QTranslator>
#include <QUrl>
#include <QVBoxLayout>
#include <QWheelEvent>

static const QString prefix = "org.mpris.MediaPlayer2.";

// The panel does not load translations for third-party plugins, so do it here.
static void loadTranslation()
{
    static bool done = false;
    if (done)
        return;
    done = true;
    auto *translator = new QTranslator(qApp);
    if (translator->load(QLocale(), "lxqt-player", "_", ":/lxqt-player/i18n"))
        qApp->installTranslator(translator);
    else
        delete translator;
}

static QString timeText(qint64 us)
{
    const qint64 s = qMax<qint64>(0, us / 1000000);
    const QString rest = QString("%1").arg(s % 60, 2, 10, QChar('0'));
    if (s < 3600)
        return QString("%1:%2").arg(s / 60).arg(rest);
    return QString("%1:%2:%3").arg(s / 3600).arg(s / 60 % 60, 2, 10, QChar('0')).arg(rest);
}

static QIcon playerIcon(const Player *p)
{
    for (const QString &name : {p->desktopEntry(), p->identity().toLower(),
                                p->service().mid(prefix.size()).section('.', 0, 0)})
        if (!name.isEmpty() && QIcon::hasThemeIcon(name))
            return QIcon::fromTheme(name);
    return QIcon::fromTheme("multimedia-player");
}

QSize PanelButton::sizeHint() const
{
    const int side = iconExtent + 6;
    if (!horizontal || title.isEmpty() || (showCover && maxWidth <= side))
        return {side, side};
    return {qMin(qMax(maxWidth, side), (showCover ? side : 6) + fontMetrics().horizontalAdvance(title) + 8), side};
}

void PanelButton::paintEvent(QPaintEvent *)
{
    QStyleOption option;
    option.initFrom(this);
    QPainter painter(this);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    style()->drawPrimitive(QStyle::PE_PanelButtonTool, &option, &painter, this);

    const int side = qMin(iconExtent, height() - 4);
    const QRect box(horizontal ? 3 : (width() - side) / 2, (height() - side) / 2, side, side);
    if (!showCover && horizontal && !title.isEmpty()) {
    } else if (art.isNull())
        QIcon::fromTheme("multimedia-player").paint(&painter, box);
    else {
        const QSize fit = art.size().scaled(box.size(), Qt::KeepAspectRatio);
        painter.drawPixmap(QStyle::alignedRect(Qt::LeftToRight, Qt::AlignCenter, fit, box), art);
    }
    const int left = showCover ? box.right() + 6 : 4;
    const QRect text(left, 0, width() - left - 3, height() - 2);
    const QString shown = overlay.isEmpty() ? title : overlay;
    if (horizontal && text.width() > 10) {
        painter.setPen(palette().color(QPalette::ButtonText));
        const int full = fontMetrics().horizontalAdvance(shown);
        if (scroll && overlay.isEmpty() && full > text.width()) {
            const int cycle = full + 40;
            painter.save();
            painter.setClipRect(text);
            for (int x : {0, cycle})
                painter.drawText(text.adjusted(x - offset % cycle, 0, x + cycle, 0), Qt::AlignLeft | Qt::AlignVCenter, shown);
            painter.restore();
        } else
            painter.drawText(text, Qt::AlignLeft | Qt::AlignVCenter,
                             fontMetrics().elidedText(shown, Qt::ElideRight, text.width()));
    }
    if (showProgress)
        painter.fillRect(QRectF(0, height() - 2, width() * progress, 2), palette().color(QPalette::Highlight));
}

Cover::Cover()
{
    setFixedHeight(230);
    auto *line = new QHBoxLayout(this);
    line->setContentsMargins(14, 14, 14, 14);
    line->setSpacing(14);
    mArt = new QLabel;
    mArt->setFixedSize(150, 150);
    mArt->setAlignment(Qt::AlignCenter);
    line->addWidget(mArt);
    auto *column = new QVBoxLayout;
    line->addLayout(column, 1);
    mTitle = new QLabel;
    mArtist = new QLabel;
    column->addStretch();
    for (QLabel *label : {mTitle, mArtist}) {
        label->setWordWrap(true);
        label->setTextFormat(Qt::PlainText);
        label->setStyleSheet("color: white; background: transparent; font-size: 12pt;");
        column->addWidget(label);
    }
    column->addStretch();
}

void Cover::setInfo(const QString &title, const QString &artist, const QPixmap &art)
{
    mTitle->setText(title);
    mArtist->setText(artist);
    if (art.isNull()) {
        mArt->setPixmap(QIcon::fromTheme("multimedia-player").pixmap(96, 96));
        mBlur = {};
    } else {
        mArt->setPixmap(art.scaled(mArt->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
        // shrinking to a few pixels and stretching back is a cheap blur
        mBlur = art.scaled(6, 6, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }
    update();
}

void Cover::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.fillRect(rect(), QColor(40, 44, 50));
    if (blur && !mBlur.isNull())
        painter.drawPixmap(rect(), mBlur);
    painter.fillRect(rect(), QColor(0, 0, 0, 110)); // keep the white text readable
}

PlayerPlugin::PlayerPlugin(const ILXQtPanelPluginStartupInfo &info)
    : ILXQtPanelPlugin(info), mPopup(&mButton)
{
    loadTranslation();
    mButton.setAutoRaise(true);
    mButton.installEventFilter(this);
    connect(&mButton, &QToolButton::clicked, this, [this] { activated(Trigger); });

    mPopup.setFixedWidth(370);
    auto *layout = new QVBoxLayout(&mPopup);
    layout->setContentsMargins(1, 1, 1, 8);
    mTabs = new QHBoxLayout;
    mTabs->setSpacing(0);
    mTabBar = new QWidget;
    mTabBar->setLayout(mTabs);
    mTabs->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(mTabBar);
    mCover = new Cover;
    layout->addWidget(mCover);
    mCover->installEventFilter(this);
    mCover->setToolTip(tr("Click to open the player"));

    auto *bar = new QHBoxLayout;
    bar->setContentsMargins(10, 0, 10, 0);
    mElapsed = new QLabel;
    mRemaining = new QLabel;
    mSeek = new QSlider(Qt::Horizontal);
    mSeek->setTracking(false);
    bar->addWidget(mElapsed);
    bar->addWidget(mSeek, 1);
    bar->addWidget(mRemaining);
    layout->addLayout(bar);

    auto *controls = new QHBoxLayout;
    controls->addStretch();
    auto control = [controls](const char *icon, const QString &tip) {
        auto *b = new QToolButton;
        b->setIcon(QIcon::fromTheme(icon));
        b->setIconSize({28, 28});
        b->setToolTip(tip);
        b->setAutoRaise(true);
        b->setFocusPolicy(Qt::NoFocus);
        controls->addWidget(b);
        return b;
    };
    mShuffle = control("media-playlist-shuffle", tr("Shuffle"));
    mPrevious = control("media-skip-backward", tr("Previous"));
    mPlay = control("media-playback-start", tr("Play / Pause"));
    mNext = control("media-skip-forward", tr("Next"));
    mLoop = control("media-playlist-repeat", tr("Repeat"));
    mShuffle->setCheckable(true);
    mLoop->setCheckable(true);
    controls->addStretch();
    layout->addLayout(controls);

    mVolumeRow = new QWidget;
    auto *volume = new QHBoxLayout(mVolumeRow);
    volume->setContentsMargins(10, 0, 10, 0);
    auto *speaker = new QLabel;
    speaker->setPixmap(QIcon::fromTheme("audio-volume-high").pixmap(18, 18));
    mVolume = new QSlider(Qt::Horizontal);
    mVolume->setRange(0, 100);
    volume->addWidget(speaker);
    volume->addWidget(mVolume, 1);
    layout->addWidget(mVolumeRow);
    connect(mVolume, &QSlider::valueChanged, this, [this](int v) {
        setVolume(targets(option("wheel", "player") == "system"), v);
    });
    connect(&mBackend, &Backend::changed, this, &PlayerPlugin::update);
    connect(&mScroll, &QTimer::timeout, this, [this] { mButton.offset += 1; mButton.update(); });
    mFlash.setSingleShot(true);
    connect(&mFlash, &QTimer::timeout, this, [this] { mButton.overlay.clear(); mButton.update(); });

    connect(mPrevious, &QToolButton::clicked, this, [this] { if (auto *p = current()) p->call("Previous"); });
    connect(mPlay, &QToolButton::clicked, this, [this] { if (auto *p = current()) p->call("PlayPause"); });
    connect(mNext, &QToolButton::clicked, this, [this] { if (auto *p = current()) p->call("Next"); });
    connect(mShuffle, &QToolButton::clicked, this, [this](bool on) { if (auto *p = current()) p->set("Shuffle", on); });
    connect(mLoop, &QToolButton::clicked, this, [this] {
        if (auto *p = current()) { // off -> playlist -> track
            const QString now = p->value("LoopStatus").toString();
            p->set("LoopStatus", QString(now == "None" ? "Playlist" : now == "Playlist" ? "Track" : "None"));
        }
    });
    connect(mSeek, &QSlider::valueChanged, this, [this](int s) {
        if (auto *p = current()) p->seekTo(qint64(s) * 1000000);
    });
    connect(&mTimer, &QTimer::timeout, this, [this] {
        if (auto *p = current(); p && p->playing()) p->pollPosition();
    });
    mTimer.start(1000);

    auto bus = QDBusConnection::sessionBus();
    bus.connect("org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "NameOwnerChanged",
                this, SLOT(ownerChanged(QString,QString,QString)));
    const QStringList names = bus.interface()->registeredServiceNames().value();
    for (const QString &name : names)
        add(name);
    rebuildTabs();
    realign();
}

void PlayerPlugin::add(const QString &service)
{
    for (const QString &word : option("ignored", "").split(',', Qt::SkipEmptyParts))
        if (!word.trimmed().isEmpty() && service.contains(word.trimmed(), Qt::CaseInsensitive))
            return;
    // playerctld only mirrors other players
    if (!service.startsWith(prefix) || service == prefix + "playerctld")
        return;
    auto *p = new Player(service, this);
    mPlayers << p;
    connect(p, &Player::changed, this, [this, p] {
        // the icon needs Identity, which arrives after the tab is created
        if (auto *tab = mPopup.findChild<QToolButton *>(p->service())) {
            tab->setIcon(playerIcon(p));
            tab->setToolTip(p->identity());
        }
        update();
    });
}

void PlayerPlugin::ownerChanged(const QString &name, const QString &, const QString &after)
{
    if (!name.startsWith(prefix))
        return;
    for (Player *p : QList<Player *>(mPlayers))
        if (p->service() == name) {
            mPlayers.removeOne(p);
            p->deleteLater();
        }
    if (!after.isEmpty())
        add(name);
    if (mPinned == name && after.isEmpty())
        mPinned.clear();
    rebuildTabs();
    update();
}

// The pinned player; otherwise the one playing, keeping the last one when paused.
Player *PlayerPlugin::current() const
{
    Player *last = nullptr, *playing = nullptr;
    for (Player *p : mPlayers) {
        if (p->service() == mPinned)
            return p;
        if (p->service() == mLastActive)
            last = p;
        if (p->playing() && !playing)
            playing = p;
    }
    if (last && (last->playing() || !playing))
        return last;
    return playing ? playing : mPlayers.value(0);
}

void PlayerPlugin::rebuildTabs()
{
    while (QLayoutItem *item = mTabs->takeAt(0)) {
        if (QWidget *w = item->widget()) {
            w->setObjectName({});
            w->hide();
            w->deleteLater();
        }
        delete item;
    }
    auto tab = [this](const QIcon &icon, const QString &tip, const QString &service) {
        auto *b = new QToolButton;
        b->setObjectName(service);
        b->setIcon(icon);
        b->setIconSize({22, 22});
        b->setToolTip(tip);
        b->setCheckable(true);
        b->setAutoExclusive(true);
        b->setChecked(service == mPinned);
        b->setFocusPolicy(Qt::NoFocus);
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        b->setStyleSheet("QToolButton { border: none; border-bottom: 2px solid transparent; background: transparent;"
                         " padding: 5px; margin: 0; } QToolButton:checked { border-bottom-color: palette(highlight); }");
        connect(b, &QToolButton::clicked, this, [this, service] {
            mPinned = service;
            update();
        });
        mTabs->addWidget(b);
    };
    tab(QIcon::fromTheme("starred", QIcon::fromTheme("rating")), tr("Active player"), {});
    for (Player *p : mPlayers)
        tab(playerIcon(p), p->identity(), p->service());
}

// Covers can be huge and are rescaled on every repaint: keep a modest copy.
static QPixmap smaller(const QPixmap &p)
{
    return p.width() > 512 || p.height() > 512 ? p.scaled(512, 512, Qt::KeepAspectRatio, Qt::SmoothTransformation) : p;
}

void PlayerPlugin::loadArt(const QString &url)
{
    if (url == mArtUrl)
        return;
    mArtUrl = url;
    mArt = {};
    const QUrl source(url);
    if (source.isLocalFile()) {
        mArt.load(source.toLocalFile());
        mArt = smaller(mArt);
    } else if (source.scheme() == "https" || source.scheme() == "http") {
        QNetworkReply *reply = mNetwork.get(QNetworkRequest(source));
        connect(reply, &QNetworkReply::finished, this, [this, reply, url] {
            reply->deleteLater();
            if (url == mArtUrl && mArt.loadFromData(reply->readAll())) {
                mArt = smaller(mArt);
                update();
            }
        });
    }
}

void PlayerPlugin::update()
{
    Player *p = current();
    if (p && p->playing())
        mLastActive = p->service();
    loadArt(p ? p->metadata().value("mpris:artUrl").toString() : QString());

    const QString title = p ? p->title() : QString();
    const qint64 length = p ? p->length() : 0;
    const qint64 position = p ? p->position() : 0;

    const QString artist = p ? p->artist() : QString();
    const QString format = option("format", "title");
    QString label = title;
    if (!artist.isEmpty() && format == "artist")
        label = artist + " - " + title;
    else if (!artist.isEmpty() && format == "both")
        label = title + " - " + artist;
    if (label != mButton.title)
        mButton.offset = 0;
    mButton.title = label;
    mButton.setVisible(p || !flag("hideIdle", false));
    const QList<Stream> list = targets(option("wheel", "player") == "system");
    mVolume->setEnabled(!list.isEmpty());
    if (!list.isEmpty() && !mVolume->isSliderDown()) {
        const QSignalBlocker block(mVolume);
        mVolume->setValue(list.first().volume);
    }
    mButton.art = mArt;
    mButton.progress = length > 0 ? qBound(0.0, double(position) / length, 1.0) : 0;
    mButton.setToolTip(p ? QString("%1\n%2").arg(title, p->artist()) : tr("No media playing"));
    // Only when the size really changes: the panel answers a layout request by
    // calling realign(), which comes back here and would loop for ever.
    if (mButton.sizeHint() != mHint) {
        mHint = mButton.sizeHint();
        mButton.updateGeometry();
    }
    mButton.update();

    mCover->setInfo(p ? title : tr("No media playing"), p ? p->artist() : QString(), mArt);
    mElapsed->setText(timeText(position));
    mRemaining->setText('-' + timeText(length - position));
    if (!mSeek->isSliderDown()) {
        const QSignalBlocker block(mSeek);
        mSeek->setRange(0, int(length / 1000000));
        mSeek->setValue(int(position / 1000000));
    }
    auto can = [p](const char *key) { return p && p->value(key).toBool(); };
    mSeek->setEnabled(can("CanSeek") && length > 0);
    mPrevious->setEnabled(can("CanGoPrevious"));
    mNext->setEnabled(can("CanGoNext"));
    mPlay->setEnabled(p);
    mPlay->setIcon(QIcon::fromTheme(p && p->playing() ? "media-playback-pause" : "media-playback-start"));
    mShuffle->setEnabled(p && p->value("Shuffle").isValid());
    mShuffle->setChecked(can("Shuffle"));
    const QString loop = p ? p->value("LoopStatus").toString() : QString();
    mLoop->setEnabled(!loop.isEmpty());
    mLoop->setChecked(!loop.isEmpty() && loop != "None");
    mLoop->setIcon(QIcon::fromTheme(loop == "Track" ? "media-playlist-repeat-song" : "media-playlist-repeat"));
}

void PlayerPlugin::activated(ActivationReason reason)
{
    if (reason != Trigger)
        return;
    if (auto *p = current())
        p->pollPosition();
    update();
    willShowWindow(&mPopup);
    mPopup.adjustSize();
    mPopup.setGeometry(calculatePopupWindowPos(mPopup.size()));
    mPopup.show();
}

void PlayerPlugin::realign()
{
    mButton.horizontal = panel()->isHorizontal();
    mButton.iconExtent = panel()->iconSize();
    mButton.maxWidth = settings()->value("width", 220).toInt();
    mButton.showCover = flag("showCover", true);
    mButton.showProgress = flag("showProgress", true);
    mButton.scroll = flag("scroll", false);
    mCover->blur = flag("blur", true);
    mCover->update();
    mTabBar->setVisible(flag("showTabs", true));
    if (!flag("showTabs", true))
        mPinned.clear();
    mVolumeRow->setVisible(flag("showVolume", true));
    if (mButton.scroll)
        mScroll.start(40);
    else
        mScroll.stop();
    update();
}

QString PlayerPlugin::option(const char *key, const char *fallback) const
{
    return settings()->value(key, fallback).toString();
}

bool PlayerPlugin::flag(const char *key, bool fallback) const
{
    return settings()->value(key, fallback).toBool();
}

// Audio streams of the current player; the default output if none matches or if asked.
QList<Stream> PlayerPlugin::targets(bool system) const
{
    QList<Stream> list;
    if (Player *p = current(); p && !system) {
        const QString names = p->identity() + ' ' + p->desktopEntry() + ' ' + p->service().mid(prefix.size());
        for (const Stream &s : mBackend.streams())
            if (s.type == Stream::App && !s.name.isEmpty() && names.contains(s.name, Qt::CaseInsensitive))
                list << s;
    }
    if (list.isEmpty() && !mBackend.master().id.isEmpty())
        list << mBackend.master();
    return list;
}

void PlayerPlugin::setVolume(const QList<Stream> &list, int value)
{
    for (const Stream &s : list)
        mBackend.setVolume(s, qBound(0, value, 100));
}

void PlayerPlugin::toggleMute()
{
    const auto list = targets(option("wheel", "player") == "system");
    for (const Stream &s : list)
        mBackend.setMuted(s, !list.first().muted);
}

void PlayerPlugin::flash(const QString &text)
{
    mButton.overlay = text;
    mButton.update();
    mFlash.start(1200);
}

bool PlayerPlugin::eventFilter(QObject *watched, QEvent *event)
{
    Player *p = current();
    if (watched == mCover) {
        if (p && event->type() == QEvent::MouseButtonRelease) {
            p->raise();
            mPopup.hide();
            return true;
        }
    } else if (event->type() == QEvent::Wheel) {
        // touchpads send many small steps: add them up to one notch
        mWheel += static_cast<QWheelEvent *>(event)->angleDelta().y();
        const int notches = mWheel / 120;
        mWheel %= 120;
        const QString action = option("wheel", "player");
        const int step = settings()->value("step", 5).toInt();
        if (!notches || action == "none")
            return true;
        if (action == "player" || action == "system") {
            const auto list = targets(action == "system");
            if (!list.isEmpty()) {
                const int value = qBound(0, list.first().volume + notches * step, 100);
                // never jump down from a boosted volume when scrolling up
                if (!(notches > 0 && list.first().volume > 100)) {
                    setVolume(list, value);
                    flash(tr("Volume: %1%").arg(value));
                }
            }
        } else if (p && action == "track")
            p->call(notches > 0 ? "Previous" : "Next");
        else if (p && action == "seek" && p->value("CanSeek").toBool())
            p->seekTo(qBound<qint64>(0, p->position() + notches * step * 1000000LL, p->length()));
        return true;
    } else if (event->type() == QEvent::MouseButtonRelease
               && static_cast<QMouseEvent *>(event)->button() == Qt::MiddleButton) {
        const QString action = option("middle", "playpause");
        if (action == "mute")
            toggleMute();
        else if (p && action != "none")
            p->call(action == "next" ? "Next" : "PlayPause");
        return true;
    }
    return QObject::eventFilter(watched, event);
}

QDialog *PlayerPlugin::configureDialog()
{
    auto *dialog = new QDialog;
    dialog->setWindowTitle(tr("Player settings"));
    auto *form = new QFormLayout(dialog);
    auto save = [this](const char *key, const QVariant &v) {
        settings()->setValue(key, v);
        realign();
    };
    using Items = QList<std::pair<QString, QString>>;
    auto combo = [&](const char *key, const char *fallback, const QString &text, const Items &items) {
        auto *box = new QComboBox;
        for (const auto &[value, name] : items)
            box->addItem(name, value);
        box->setCurrentIndex(qMax(0, box->findData(option(key, fallback))));
        connect(box, &QComboBox::currentIndexChanged, this, [box, key, save] { save(key, box->currentData()); });
        form->addRow(text, box);
    };
    auto number = [&](const char *key, int fallback, int min, int max, const QString &text) {
        auto *spin = new QSpinBox;
        spin->setRange(min, max);
        spin->setValue(settings()->value(key, fallback).toInt());
        connect(spin, &QSpinBox::valueChanged, this, [key, save](int v) { save(key, v); });
        form->addRow(text, spin);
    };
    auto check = [&](const char *key, bool fallback, const QString &text) {
        auto *box = new QCheckBox(text);
        box->setChecked(flag(key, fallback));
        connect(box, &QCheckBox::toggled, this, [key, save](bool on) { save(key, on); });
        form->addRow(box);
    };
    combo("wheel", "player", tr("Mouse wheel"),
          {{"player", tr("Player volume")}, {"system", tr("System volume")}, {"track", tr("Change track")},
           {"seek", tr("Seek")}, {"none", tr("Nothing")}});
    number("step", 5, 1, 30, tr("Wheel step (% or seconds)"));
    combo("middle", "playpause", tr("Middle click"),
          {{"playpause", tr("Play / Pause")}, {"next", tr("Next")}, {"mute", tr("Mute")}, {"none", tr("Nothing")}});
    combo("format", "title", tr("Panel text"),
          {{"title", tr("Title")}, {"artist", tr("Artist - Title")}, {"both", tr("Title - Artist")}});
    number("width", 220, 0, 600, tr("Maximum width in panel (px)"));
    check("showCover", true, tr("Show cover in panel"));
    check("showProgress", true, tr("Show progress line"));
    check("scroll", false, tr("Scroll long text"));
    check("hideIdle", false, tr("Hide when there is no player"));
    check("blur", true, tr("Blurred cover background"));
    check("showTabs", true, tr("Show player tabs"));
    check("showVolume", true, tr("Show volume slider"));
    auto *ignored = new QLineEdit(option("ignored", ""));
    ignored->setPlaceholderText("firefox, vlc");
    connect(ignored, &QLineEdit::editingFinished, this, [this, ignored] { settings()->setValue("ignored", ignored->text()); });
    form->addRow(tr("Ignored players (restart panel)"), ignored);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::close);
    form->addRow(buttons);
    return dialog;
}
