#pragma once

#include "backend.h"
#include "config.h"
#include "ilxqtpanelplugin.h"
#include "pluginsettings.h"

#include <QBoxLayout>
#include <QFileSystemWatcher>
#include <QTranslator>
#include <QHash>
#include <QMenu>
#include <QPointer>
#include <QTimer>
#include <QToolButton>

struct App {
    QString key;
    QString desktopFile;
    QString name;
    QIcon icon;
};

struct Style {
    int indicator = 0;
    int thickness = 3;
    int edge = 0;
    int highlight = 0;
    QColor active;
    QColor inactive;
    bool badge = true;
    bool locked = false;
};

class AppButton : public QToolButton
{
    Q_OBJECT
public:
    AppButton(const App &app, ILXQtPanel *panel, const Style *style, QWidget *parent);

    App app;
    QString id;
    QList<Window> windows;

signals:
    void stepped(int delta);
    void middleClicked();

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;

private:
    ILXQtPanel *panel;
    const Style *style;
    QPoint pressPos;
};

class Docky : public QObject, public ILXQtPanelPlugin
{
    Q_OBJECT
public:
    explicit Docky(const ILXQtPanelPluginStartupInfo &startupInfo);
    ~Docky() override;

    QWidget *widget() override { return container; }
    QString themeId() const override { return QStringLiteral("Docky"); }
    bool isSeparate() const override { return true; }
    void realign() override;
    Flags flags() const override { return HaveConfigDialog; }
    QDialog *configureDialog() override;
    void settingsChanged() override { load(); }
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void load();
    void refresh();
    void applyLayout(AppButton *button, int size);
    int thickness() const;
    int baseSize() const;
    void magnify(const QPoint &cursor);
    void resetZoom();
    void updateExtras();
    void updateTrash();
    void emptyTrash();
    void showTrashMenu();
    void pin(const QStringList &keys, const QString &target);
    void move(const QString &source, const QString &target, bool after);
    void sortPinned();
    App resolve(const QString &appId);
    QString findDesktopFile(const QString &appId);
    AppButton *createButton(const App &app);
    void clicked(AppButton *button);
    void cycle(AppButton *button, int delta);
    void launch(const App &app);
    void showMenu(AppButton *button);
    void showWindows(AppButton *button, bool hover = false);
    void savePinned();

    QWidget *container;
    QBoxLayout *layout;
    Backend *backend;
    QTimer timer;
    QList<int> geometry;
    QTimer showTimer;
    QTimer hideTimer;
    QPointer<AppButton> hovered;
    QPointer<QFrame> popup;
    bool previews = true;
    QStringList pinned;
    QStringList order;
    Style style;
    int iconSize = 0;
    bool showRunning = true;
    bool currentOnly = false;
    bool showAdd = true;
    bool grouped = true;
    bool showTitles = false;
    int titleWidth = 200;
    int verticalTitle = 0;
    bool uniform = true;
    bool dock = false;
    bool dockBackground = true;
    bool showTrash = true;
    bool showDownloads = true;
    int zoom = 150;
    int previewWidth = 240;
    QFrame *separator;
    QToolButton *downloadsButton;
    QToolButton *trashButton;
    QFileSystemWatcher trashWatcher;
    QHash<QString, QString> index;
    QFileSystemWatcher watcher;
    QTranslator translator;
    QToolButton *addButton;
    QPointer<ConfigDialog> dialog;
    QList<AppButton *> buttons;
    QHash<QString, App> cache;
};

class DockyLibrary : public QObject, public ILXQtPanelPluginLibrary
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID "lxqt.org/Panel/PluginInterface/3.0")
    Q_INTERFACES(ILXQtPanelPluginLibrary)
public:
    ILXQtPanelPlugin *instance(const ILXQtPanelPluginStartupInfo &startupInfo) const override
    {
        return new Docky(startupInfo);
    }
};
