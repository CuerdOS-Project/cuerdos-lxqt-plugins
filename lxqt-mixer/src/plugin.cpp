#include "plugin.h"
#include <pluginsettings.h>
#include <QApplication>
#include <QCheckBox>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingReply>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTranslator>
#include <QMouseEvent>
#include <QStandardPaths>
#include <QWheelEvent>

// The panel does not load translations for third-party plugins, so do it here.
static void loadTranslation()
{
    static bool done = false;
    if (done)
        return;
    done = true;
    auto *translator = new QTranslator(qApp);
    if (translator->load(QLocale(), "lxqt-mixer", "_", ":/lxqt-mixer/i18n"))
        qApp->installTranslator(translator);
    else
        delete translator; // other languages stay in English
}

// Panel themes draw a box around every button; inside the popup only icons are wanted.
static const char *flatButton =
    "QToolButton { border: none; background: transparent; padding: 0; margin: 0; }"
    "QToolButton:hover { background: palette(midlight); border-radius: 4px; }";

static QIcon volumeIcon(int volume, bool muted)
{
    const char *level = muted || volume == 0 ? "muted" : volume < 34 ? "low" : volume < 67 ? "medium" : "high";
    return QIcon::fromTheme(QString("audio-volume-%1").arg(level));
}

Mixer::Mixer(const ILXQtPanelPluginStartupInfo &info)
    : ILXQtPanelPlugin(info), mPopup(&mButton)
{
    loadTranslation();
    mButton.setAutoRaise(true);
    mButton.installEventFilter(this);
    connect(&mButton, &QToolButton::clicked, this, [this] { activated(Trigger); });

    mPopup.setFixedWidth(320);
    auto *layout = new QVBoxLayout(&mPopup);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(6);
    auto *header = new QHBoxLayout;
    header->setSpacing(4);
    layout->addLayout(header);
    mTabs = new QStackedWidget;
    layout->addWidget(mTabs);

    int i = 0;
    for (auto [title, target] : {std::pair{tr("Devices"), &mDevices}, std::pair{tr("Applications"), &mApps}}) {
        auto *page = new QWidget;
        *target = new QVBoxLayout(page);
        (*target)->setSpacing(4);
        (*target)->setContentsMargins(0, 0, 0, 0);
        mScroll[i] = new QScrollArea;
        mScroll[i]->setWidgetResizable(true);
        mScroll[i]->setFrameShape(QFrame::NoFrame);
        mScroll[i]->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        mScroll[i]->setWidget(page);
        page->setAutoFillBackground(false); // let the theme background show
        mScroll[i]->viewport()->setAutoFillBackground(false);
        mTabs->addWidget(mScroll[i]);

        auto *tab = new QToolButton;
        tab->setText(title);
        tab->setCheckable(true);
        tab->setAutoExclusive(true);
        tab->setChecked(i == 0);
        tab->setFocusPolicy(Qt::NoFocus);
        tab->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        tab->setStyleSheet("QToolButton { border: none; border-bottom: 2px solid transparent;"
                           "              background: transparent; padding: 3px; margin: 0; }"
                           "QToolButton:checked { border-bottom-color: palette(highlight); }");
        connect(tab, &QToolButton::clicked, this, [this, i] {
            mTabs->setCurrentIndex(i);
            fitPopup();
        });
        header->addWidget(tab, 1);
        ++i;
    }
    auto addButton = [header](const char *icon, const QString &tip) {
        auto *button = new QToolButton;
        button->setIcon(QIcon::fromTheme(icon));
        button->setToolTip(tip);
        button->setStyleSheet(flatButton);
        button->setFixedSize(24, 24);
        button->setFocusPolicy(Qt::NoFocus);
        header->addWidget(button);
        return button;
    };
    connect(addButton("audio-card", tr("Open advanced mixer")), &QToolButton::clicked,
            this, &Mixer::openExternal);
    connect(addButton("configure", tr("Settings")), &QToolButton::clicked, this, [this] {
        mPopup.hide();
        if (!mConfig) {
            mConfig = configureDialog();
            mConfig->setAttribute(Qt::WA_DeleteOnClose);
        }
        mConfig->show();
        mConfig->raise();
    });

    connect(&mBackend, &Backend::changed, this, &Mixer::update);
    update();
}

Mixer::~Mixer() = default;

int Mixer::maxVolume() const
{
    return settings()->value("allowBoost", false).toBool() ? 150 : 100;
}

int Mixer::step() const
{
    return settings()->value("step", 5).toInt();
}

bool Mixer::visible(const Stream &s) const
{
    if (s.type == Stream::Source && !settings()->value("showInputs", true).toBool())
        return false;
    return s.isDefault || s.available || !settings()->value("hideUnavailable", true).toBool();
}

void Mixer::activated(ActivationReason reason)
{
    if (reason != Trigger)
        return;
    update();
    fitPopup();
    willShowWindow(&mPopup);
    mPopup.show();
    fitPopup(); // again, now that style and fonts are applied
}

// Height follows the current tab, up to 70% of the screen; then it scrolls.
void Mixer::fitPopup()
{
    QWidget *page = mScroll[mTabs->currentIndex()]->widget();
    page->layout()->activate();
    const int limit = mButton.screen()->availableGeometry().height() * 7 / 10;
    const int height = qMin(page->sizeHint().height(), limit);
    for (auto *scroll : mScroll)
        scroll->setFixedHeight(height);
    mTabs->updateGeometry();
    mPopup.layout()->invalidate();
    mPopup.layout()->activate();
    mPopup.resize(mPopup.width(), mPopup.sizeHint().height());
    mPopup.setGeometry(calculatePopupWindowPos(mPopup.size()));
}

void Mixer::update()
{
    const Stream m = mBackend.master();
    mButton.setIcon(volumeIcon(m.volume, m.muted));
    mButton.setToolTip(m.id.isEmpty() ? tr("No audio device") : QString("%1: %2%").arg(m.name).arg(m.volume));

    // Notify changes of the default output: wheel, media keys or other programs.
    if (!m.id.isEmpty()) {
        const bool sameDevice = mLast.id == m.id;
        const bool differs = mLast.volume != m.volume || mLast.muted != m.muted;
        mLast = m;
        if (sameDevice && differs && !mPopup.isVisible()
            && settings()->value("notifications", true).toBool())
            notify(m);
    }

    // Rebuild only when the list changes; otherwise update values in place.
    QString signature = QString("%1|%2").arg(maxVolume()).arg(step());
    for (const Stream &s : mBackend.streams())
        if (visible(s))
            signature += '|' + s.key() + s.name;
    if (signature != mSignature) {
        mSignature = signature;
        rebuild();
        if (mPopup.isVisible())
            fitPopup();
        return;
    }
    for (const Stream &s : mBackend.streams()) {
        auto it = mRows.find(s.key());
        if (it == mRows.end())
            continue;
        it->stream = s;
        if (!it->slider->isSliderDown()) {
            const QSignalBlocker block(it->slider);
            it->slider->setMaximum(qMax(maxVolume(), s.volume));
            it->slider->setValue(s.volume);
        }
        it->mute->setIcon(volumeIcon(s.volume, s.muted));
        if (it->def)
            it->def->setChecked(s.isDefault);
    }
}

void Mixer::notify(const Stream &s)
{
    auto message = QDBusMessage::createMethodCall("org.freedesktop.Notifications", "/org/freedesktop/Notifications",
                                                  "org.freedesktop.Notifications", "Notify");
    const QString text = s.muted ? tr("Muted") : tr("Volume: %1%").arg(s.volume);
    const QVariantMap hints{{"transient", true}, {"value", s.volume}};
    message << "lxqt-mixer" << mNotificationId << volumeIcon(s.volume, s.muted).name() << text
            << s.shortName << QStringList() << hints << 1500;
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        const QDBusPendingReply<uint> reply = *watcher;
        if (reply.isValid())
            mNotificationId = reply.value(); // replace it next time instead of stacking
        watcher->deleteLater();
    });
}

void Mixer::rebuild()
{
    mRows.clear();
    for (auto *layout : {mDevices, mApps})
        while (QLayoutItem *item = layout->takeAt(0)) {
            if (QWidget *w = item->widget()) {
                w->hide();
                w->deleteLater();
            }
            delete item;
        }
    int section = -1;
    for (const Stream &s : mBackend.streams()) {
        if (!visible(s))
            continue;
        if (s.type != Stream::App && s.type != section) {
            section = s.type;
            auto *header = new QLabel(s.type == Stream::Sink ? tr("Output") : tr("Input"));
            QFont font = header->font();
            font.setBold(true);
            header->setFont(font);
            mDevices->addWidget(header);
        }
        (s.type == Stream::App ? mApps : mDevices)->addWidget(row(s));
    }
    for (auto *layout : {mDevices, mApps}) {
        if (layout->isEmpty())
            layout->addWidget(new QLabel(tr("Nothing to show")));
        layout->addStretch();
    }
}

// One line per stream, mirrored: [mute] [name ▮▮▮ percent] [default]
QWidget *Mixer::row(const Stream &s)
{
    auto *box = new QWidget;
    auto *line = new QHBoxLayout(box);
    line->setContentsMargins(0, 0, 0, 0);
    line->setSpacing(4);
    auto side = [line](QToolButton *button) {
        button->setStyleSheet(flatButton);
        button->setFixedSize(24, 24);
        button->setFocusPolicy(Qt::NoFocus);
        line->addWidget(button);
    };

    auto *mute = new QToolButton;
    mute->setIcon(volumeIcon(s.volume, s.muted));
    mute->setToolTip(tr("Mute"));
    side(mute);

    auto *slider = new VolumeBar(s.shortName);
    slider->setToolTip(s.name);
    slider->setRange(0, qMax(maxVolume(), s.volume)); // never hide an existing boost
    slider->setSingleStep(step());
    slider->setPageStep(step());
    slider->setValue(s.volume);
    line->addWidget(slider, 1);

    QToolButton *def = nullptr;
    if (s.type != Stream::App) {
        def = new QToolButton;
        def->setCheckable(true);
        def->setText("○");
        connect(def, &QToolButton::toggled, def, [def](bool on) { def->setText(on ? "●" : "○"); });
        def->setChecked(s.isDefault);
        def->setToolTip(s.type == Stream::Sink ? tr("Default output") : tr("Default input"));
        side(def);
    } else {
        line->addSpacing(28); // keep both margins equal
    }

    const QString key = s.key();
    mRows.insert(key, {s, slider, mute, def});
    connect(mute, &QToolButton::clicked, this, [this, key] {
        const Stream now = mRows.value(key).stream;
        mBackend.setMuted(now, !now.muted);
    });
    connect(slider, &QSlider::valueChanged, this, [this, key](int v) {
        mBackend.setVolume(mRows.value(key).stream, v);
    });
    if (def)
        connect(def, &QToolButton::clicked, this, [this, key, def] {
            def->setChecked(true); // clicking the current default must not uncheck it
            mBackend.setDefault(mRows.value(key).stream);
        });
    return box;
}

void VolumeBar::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const QRectF area = rect();
    QPainterPath shape;
    shape.addRoundedRect(area, 4, 4);
    painter.setClipPath(shape);

    QColor back = palette().color(QPalette::WindowText);
    back.setAlpha(28);
    painter.fillRect(area, back);
    QColor fill = palette().color(QPalette::Highlight);
    fill.setAlpha(170);
    const double part = maximum() > 0 ? double(value()) / maximum() : 0;
    painter.fillRect(QRectF(0, 0, area.width() * part, area.height()), fill);

    painter.setPen(palette().color(QPalette::WindowText));
    const QString percent = QString("%1%").arg(value());
    const QRect text = rect().adjusted(8, 0, -8, 0);
    const int room = text.width() - fontMetrics().horizontalAdvance("150%") - 8;
    painter.drawText(text, Qt::AlignLeft | Qt::AlignVCenter, fontMetrics().elidedText(mName, Qt::ElideRight, room));
    painter.drawText(text, Qt::AlignRight | Qt::AlignVCenter, percent);
}

void VolumeBar::seek(const QMouseEvent *event)
{
    setValue(qRound(qBound(0.0, event->position().x() / width(), 1.0) * maximum()));
}

void VolumeBar::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        setSliderDown(true);
        seek(event);
    }
}

void VolumeBar::mouseMoveEvent(QMouseEvent *event)
{
    if (isSliderDown())
        seek(event);
}

void VolumeBar::mouseReleaseEvent(QMouseEvent *)
{
    setSliderDown(false);
}

void VolumeBar::wheelEvent(QWheelEvent *event)
{
    const int delta = event->angleDelta().y();
    if (delta)
        setValue(value() + (delta > 0 ? singleStep() : -singleStep()));
    event->accept();
}

void Mixer::settingsChanged()
{
    update();
}

QDialog *Mixer::configureDialog()
{
    auto *dialog = new QDialog;
    dialog->setWindowTitle(tr("Mixer settings"));
    auto *form = new QFormLayout(dialog);
    auto check = [&](const char *key, bool fallback, const QString &text) {
        auto *box = new QCheckBox(text);
        box->setChecked(settings()->value(key, fallback).toBool());
        connect(box, &QCheckBox::toggled, this, [this, key](bool on) {
            settings()->setValue(key, on);
            update();
        });
        form->addRow(box);
    };
    check("notifications", true, tr("Show volume notifications"));
    check("muteOnMiddleClick", true, tr("Mute on middle click"));
    check("allowBoost", false, tr("Allow volume above 100% (up to 150%)"));
    check("showInputs", true, tr("Show input devices"));
    check("hideUnavailable", true, tr("Hide unplugged devices"));

    auto *spin = new QSpinBox;
    spin->setRange(1, 20);
    spin->setSuffix("%");
    spin->setValue(step());
    connect(spin, &QSpinBox::valueChanged, this, [this](int v) {
        settings()->setValue("step", v);
        update();
    });
    form->addRow(tr("Volume step"), spin);

    auto *command = new QLineEdit(settings()->value("externalMixer").toString());
    command->setPlaceholderText("pavucontrol-qt");
    connect(command, &QLineEdit::editingFinished, this, [this, command] {
        settings()->setValue("externalMixer", command->text());
    });
    form->addRow(tr("External mixer"), command);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::close);
    form->addRow(buttons);
    return dialog;
}

void Mixer::openExternal()
{
    mPopup.hide();
    QStringList command = QProcess::splitCommand(settings()->value("externalMixer").toString());
    if (command.isEmpty())
        for (const char *candidate : {"pavucontrol-qt", "pavucontrol", "pwvucontrol", "qasmixer"})
            if (!QStandardPaths::findExecutable(candidate).isEmpty()) {
                command = QStringList{candidate};
                break;
            }
    if (command.isEmpty())
        command = QStringList{"qterminal", "-e", "alsamixer"};
    const QString program = command.takeFirst();
    QProcess::startDetached(program, command);
}

bool Mixer::eventFilter(QObject *watched, QEvent *event)
{
    const Stream m = mBackend.master();
    if (!m.id.isEmpty() && event->type() == QEvent::Wheel) {
        const int delta = static_cast<QWheelEvent *>(event)->angleDelta().y();
        if (delta)
        {
            // going down from a boost must not jump to the limit
            const int top = qMax(maxVolume(), m.volume);
            mBackend.setVolume(m, qBound(0, m.volume + (delta > 0 ? step() : -step()), top));
        }
        return true;
    }
    if (!m.id.isEmpty() && event->type() == QEvent::MouseButtonRelease
        && static_cast<QMouseEvent *>(event)->button() == Qt::MiddleButton
        && settings()->value("muteOnMiddleClick", true).toBool()) {
        mBackend.setMuted(m, !m.muted);
        return true;
    }
    return QObject::eventFilter(watched, event);
}
