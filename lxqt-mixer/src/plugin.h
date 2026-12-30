#pragma once
#include "backend.h"
#include <ilxqtpanelplugin.h>
#include <QDialog>
#include <QFrame>
#include <QHash>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QSlider>
#include <QStackedWidget>
#include <QToolButton>
#include <QVBoxLayout>

// Same class name as lxqt-panel's volume popup, so panel themes style this one too.
class VolumePopup : public QDialog {
    Q_OBJECT
public:
    explicit VolumePopup(QWidget *parent) : QDialog(parent, Qt::Popup) {}
};

// A slider drawn as one bar with the device name and percentage inside.
class VolumeBar : public QSlider {
public:
    explicit VolumeBar(const QString &name) : QSlider(Qt::Horizontal), mName(name) { setFixedHeight(24); }
protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
private:
    void seek(const QMouseEvent *event);
    QString mName;
};

class Mixer : public QObject, public ILXQtPanelPlugin {
    Q_OBJECT
public:
    explicit Mixer(const ILXQtPanelPluginStartupInfo &info);
    ~Mixer() override;
    QWidget *widget() override { return &mButton; }
    QString themeId() const override { return "Volume"; }
    void activated(ActivationReason reason) override;
    Flags flags() const override { return HaveConfigDialog; }
    QDialog *configureDialog() override;
    void settingsChanged() override;
protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
private:
    void update();
    void rebuild();
    void openExternal();
    struct Row {
        Stream stream;
        QSlider *slider;
        QToolButton *mute;
        QToolButton *def;
    };
    QWidget *row(const Stream &s);
    void fitPopup();
    void notify(const Stream &s);
    Stream mLast{Stream::Sink, {}, {}};
    uint mNotificationId = 0;
    bool visible(const Stream &s) const;
    int maxVolume() const;
    int step() const;
    QHash<QString, Row> mRows;
    QString mSignature;
    QScrollArea *mScroll[2];
    QPointer<QDialog> mConfig;
    Backend mBackend;
    QToolButton mButton;
    VolumePopup mPopup;
    QStackedWidget *mTabs;
    QVBoxLayout *mDevices, *mApps;
};

class MixerLibrary : public QObject, public ILXQtPanelPluginLibrary {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID "lxqt.org/Panel/PluginInterface/3.0")
    Q_INTERFACES(ILXQtPanelPluginLibrary)
public:
    ILXQtPanelPlugin *instance(const ILXQtPanelPluginStartupInfo &info) const override
    {
        return new Mixer(info);
    }
};
