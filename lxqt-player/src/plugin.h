#pragma once
#include "backend.h"
#include "player.h"
#include <ilxqtpanelplugin.h>
#include <QDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QNetworkAccessManager>
#include <QPixmap>
#include <QSlider>
#include <QTimer>
#include <QToolButton>

// Same class as in lxqt-mixer, so panel themes style both popups.
class VolumePopup : public QDialog {
    Q_OBJECT
public:
    explicit VolumePopup(QWidget *parent) : QDialog(parent, Qt::Popup) {}
};

// Panel item: cover, title and a thin progress line below.
class PanelButton : public QToolButton {
public:
    QString title;
    QPixmap art;
    double progress = 0;
    int iconExtent = 22;
    int maxWidth = 220;
    bool horizontal = true;
    bool showCover = true, showProgress = true, scroll = false;
    QString overlay; // temporary message, such as the volume
    int offset = 0;
    QSize sizeHint() const override;
protected:
    void paintEvent(QPaintEvent *) override;
};

// Cover, title and artist over a blurred copy of the cover.
class Cover : public QWidget {
public:
    Cover();
    bool blur = true;
    void setInfo(const QString &title, const QString &artist, const QPixmap &art);
protected:
    void paintEvent(QPaintEvent *) override;
private:
    QLabel *mArt, *mTitle, *mArtist;
    QPixmap mBlur;
};

class PlayerPlugin : public QObject, public ILXQtPanelPlugin {
    Q_OBJECT
public:
    explicit PlayerPlugin(const ILXQtPanelPluginStartupInfo &info);
    QWidget *widget() override { return &mButton; }
    QString themeId() const override { return "Player"; }
    Flags flags() const override { return HaveConfigDialog; }
    QDialog *configureDialog() override;
    void activated(ActivationReason reason) override;
    void realign() override;
    void settingsChanged() override { realign(); }
protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
private slots:
    void ownerChanged(const QString &name, const QString &before, const QString &after);
private:
    void add(const QString &service);
    Player *current() const;
    void update();
    void rebuildTabs();
    void loadArt(const QString &url);
    QString option(const char *key, const char *fallback) const;
    bool flag(const char *key, bool fallback) const;
    QList<Stream> targets(bool system) const;
    void setVolume(const QList<Stream> &list, int value);
    void toggleMute();
    void flash(const QString &text);

    Backend mBackend;
    QSlider *mVolume;
    QWidget *mVolumeRow, *mTabBar;
    QTimer mScroll, mFlash;
    int mWheel = 0;

    PanelButton mButton;
    VolumePopup mPopup;
    QList<Player *> mPlayers;
    QString mPinned; // empty: follow whatever is playing (the star tab)
    QString mLastActive;
    QString mArtUrl;
    QPixmap mArt;
    QNetworkAccessManager mNetwork;
    QTimer mTimer;
    QSize mHint;
    QHBoxLayout *mTabs;
    Cover *mCover;
    QSlider *mSeek;
    QLabel *mElapsed, *mRemaining;
    QToolButton *mShuffle, *mPrevious, *mPlay, *mNext, *mLoop;
};

class PlayerLibrary : public QObject, public ILXQtPanelPluginLibrary {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID "lxqt.org/Panel/PluginInterface/3.0")
    Q_INTERFACES(ILXQtPanelPluginLibrary)
public:
    ILXQtPanelPlugin *instance(const ILXQtPanelPluginStartupInfo &info) const override
    {
        return new PlayerPlugin(info);
    }
};
