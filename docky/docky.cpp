#include "docky.h"
#include "popup.h"
#include "trash.h"

#include <QSet>
#include <XdgDesktopFile>
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QMessageBox>
#include <QProcess>
#include <QDirIterator>
#include <QDrag>
#include <QDragEnterEvent>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QStandardPaths>

#include <cmath>

static const QString Mime = QStringLiteral("application/x-docky-app");

AppButton::AppButton(const App &app, ILXQtPanel *panel, const Style *style, QWidget *parent)
    : QToolButton(parent), app(app), panel(panel), style(style)
{
    setAutoRaise(true);
    setAcceptDrops(true);
}

void AppButton::paintEvent(QPaintEvent *event)
{
    bool active = false;
    for (const Window &w : std::as_const(windows))
        active |= w.active;

    const QColor accent = style->active.isValid() ? style->active : palette().color(QPalette::Highlight);
    const QColor idle = style->inactive.isValid() ? style->inactive : palette().color(QPalette::WindowText);
    {
        QPainter p(this);
        if (active && style->highlight) {
            QColor fill = accent;
            fill.setAlpha(60);
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(style->highlight == 2 ? QPen(accent, 1) : QPen(Qt::NoPen));
            p.setBrush(style->highlight == 1 ? QBrush(fill) : QBrush(Qt::NoBrush));
            p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 4, 4);
        }
    }
    QToolButton::paintEvent(event);
    if (windows.isEmpty())
        return;

    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);

    if (style->badge && windows.size() > 1 && toolButtonStyle() == Qt::ToolButtonIconOnly) {
        const QRect circle(width() - 13, height() / 2 - 12, 12, 12);
        p.setBrush(accent);
        p.drawEllipse(circle);
        p.setPen(palette().color(QPalette::HighlightedText));
        QFont f = font();
        f.setPixelSize(9);
        p.setFont(f);
        p.drawText(circle, Qt::AlignCenter, QString::number(windows.size()));
        p.setPen(Qt::NoPen);
    }

    const int kind = style->indicator;
    if (kind == 2)
        return;

    const bool horizontal = panel->isHorizontal();
    bool near = horizontal ? panel->position() == ILXQtPanel::PositionTop
                           : panel->position() == ILXQtPanel::PositionLeft;
    if (style->edge == 1)
        near = !near;

    const int side = horizontal ? width() : height();
    const int thick = kind == 1 || kind >= 5 ? style->thickness + 1 : style->thickness;
    const int count = kind == 3 ? 1 : qMin(int(windows.size()), 4);
    int length = thick;
    if (kind == 0)
        length = active && count == 1 ? 12 : 4;
    else if (kind == 3)
        length = side - 4;
    else if (kind == 4)
        length = (side - 4 - (count - 1) * 2) / count;

    int offset = (side - count * length - (count - 1) * 2) / 2;
    const int cross = near ? 0 : (horizontal ? height() : width()) - thick;
    p.setBrush(active ? accent : idle);

    for (int i = 0; i < count; ++i, offset += length + 2) {
        const QRectF r = horizontal ? QRectF(offset, cross, length, thick)
                                    : QRectF(cross, offset, thick, length);
        if (kind == 1)
            p.drawEllipse(r);
        else if (kind == 6)
            p.drawPolygon(QPolygonF({{r.center().x(), r.top()}, {r.right(), r.center().y()},
                                     {r.center().x(), r.bottom()}, {r.left(), r.center().y()}}));
        else
            p.drawRect(r);
    }
}

void AppButton::mousePressEvent(QMouseEvent *event)
{
    pressPos = event->position().toPoint();
    QToolButton::mousePressEvent(event);
}

void AppButton::mouseMoveEvent(QMouseEvent *event)
{
    if (style->locked || !(event->buttons() & Qt::LeftButton)
        || (event->position().toPoint() - pressPos).manhattanLength() < QApplication::startDragDistance())
        return;
    setDown(false);
    auto *data = new QMimeData;
    data->setData(Mime, app.key.toUtf8());
    auto *drag = new QDrag(this);
    drag->setMimeData(data);
    drag->setPixmap(icon().pixmap(iconSize()));
    drag->exec(Qt::MoveAction | Qt::CopyAction);
}

void AppButton::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::MiddleButton && rect().contains(event->position().toPoint()))
        emit middleClicked();
    QToolButton::mouseReleaseEvent(event);
}

void AppButton::wheelEvent(QWheelEvent *event)
{
    if (const int delta = event->angleDelta().y())
        emit stepped(delta > 0 ? -1 : 1);
}

Docky::Docky(const ILXQtPanelPluginStartupInfo &startupInfo)
    : ILXQtPanelPlugin(startupInfo),
      container(new QWidget),
      layout(new QBoxLayout(QBoxLayout::LeftToRight, container)),
      backend(Backend::create(this)),
      addButton(new QToolButton(container))
{
    if (translator.load(QLocale(), QStringLiteral("docky"), QStringLiteral("_"), QStringLiteral(":/docky/i18n")))
        QCoreApplication::installTranslator(&translator);

    separator = new QFrame(container);
    downloadsButton = new QToolButton(container);
    trashButton = new QToolButton(container);
    container->setObjectName(QStringLiteral("DockyDock"));
    container->setAttribute(Qt::WA_StyledBackground);
    for (QToolButton *b : {downloadsButton, trashButton}) {
        b->setAutoRaise(true);
        b->setMouseTracking(true);
        b->installEventFilter(this);
    }
    addButton->setMouseTracking(true);
    container->setMouseTracking(true);
    downloadsButton->setIcon(QIcon::fromTheme(QStringLiteral("folder-download"), QIcon::fromTheme(QStringLiteral("folder"))));
    downloadsButton->setToolTip(tr("Downloads"));
    connect(downloadsButton, &QToolButton::clicked, this, [] {
        QProcess::startDetached(QStringLiteral("xdg-open"),
                                {QStandardPaths::writableLocation(QStandardPaths::DownloadLocation)});
    });
    trashButton->setAcceptDrops(true);
    trashButton->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(trashButton, &QToolButton::clicked, this, [] { openTrash(); });
    connect(trashButton, &QWidget::customContextMenuRequested, this, [this] { showTrashMenu(); });
    connect(&trashWatcher, &QFileSystemWatcher::directoryChanged, this, [this] { updateTrash(); });
    QDir().mkpath(trashFiles());
    trashWatcher.addPath(trashFiles());

    order = settings()->value(QStringLiteral("order")).toStringList();
    layout->setContentsMargins(0, 0, 0, 0);
    addButton->setAutoRaise(true);
    addButton->setIcon(QIcon::fromTheme(QStringLiteral("list-add")));
    addButton->setToolTip(tr("Add applications, or drop them here"));
    addButton->setAcceptDrops(true);
    addButton->installEventFilter(this);
    container->setAcceptDrops(true);
    container->installEventFilter(this);
    connect(addButton, &QToolButton::clicked, this, [this] {
        const QStringList keys = pickApps(nullptr);
        if (!keys.isEmpty())
            pin(keys, {});
    });

    timer.setSingleShot(true);
    timer.setInterval(30);
    connect(&timer, &QTimer::timeout, this, &Docky::refresh);
    const auto schedule = [this] {
        if (!timer.isActive())
            timer.start();
    };
    connect(backend, &Backend::changed, this, schedule);
    connect(&watcher, &QFileSystemWatcher::directoryChanged, this, [this, schedule] {
        index.clear();
        cache.clear();
        schedule();
    });
    const auto dirs = QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation);
    for (const QString &dir : dirs)
        if (QFileInfo::exists(dir))
            watcher.addPath(dir);

    showTimer.setSingleShot(true);
    showTimer.setInterval(150);
    hideTimer.setSingleShot(true);
    hideTimer.setInterval(300);
    connect(&showTimer, &QTimer::timeout, this, [this] {
        if (hovered && hovered->underMouse() && !hovered->windows.isEmpty())
            showWindows(hovered, true);
    });
    connect(&hideTimer, &QTimer::timeout, this, [this] {
        if (popup)
            popup->close();
    });

    realign();
    load();
}

Docky::~Docky()
{
    delete dialog;
    delete container;
}

void Docky::realign()
{
    // The panel calls this after every layout request, including the ones a refresh
    // causes: going on without a real change would loop for ever.
    const bool horizontal = panel()->isHorizontal();
    const QList<int> now{horizontal, int(panel()->position()), thickness(), panel()->iconSize()};
    if (now == geometry)
        return;
    geometry = now;
    layout->setDirection(horizontal ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom);
    addButton->setSizePolicy(horizontal ? QSizePolicy::Fixed : QSizePolicy::Expanding,
                             horizontal ? QSizePolicy::Expanding : QSizePolicy::Fixed);
    timer.start();
}

QString Docky::findDesktopFile(const QString &appId)
{
    if (index.isEmpty()) {
        QHash<QString, QString> ids, classes, tails;
        const auto dirs = QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation);
        for (const QString &dir : dirs) {
            QDirIterator it(dir, {QStringLiteral("*.desktop")}, QDir::Files, QDirIterator::Subdirectories);
            while (it.hasNext()) {
                const QString path = it.next();
                const QString base = it.fileInfo().completeBaseName().toLower();
                if (ids.contains(base))
                    continue;
                ids.insert(base, path);
                tails.insert(base.section('.', -1), path);
                XdgDesktopFile file;
                if (file.load(path))
                    classes.insert(file.value(QStringLiteral("StartupWMClass")).toString().toLower(), path);
            }
        }
        index = tails;
        index.insert(classes);
        index.insert(ids);
        index.remove(QString());
    }
    return index.value(appId.toLower());
}

App Docky::resolve(const QString &appId)
{
    const auto cached = cache.constFind(appId);
    if (cached != cache.constEnd())
        return *cached;

    const bool isPath = appId.startsWith('/');
    App app;
    app.desktopFile = isPath ? appId : findDesktopFile(appId);
    app.key = isPath ? appId
        : app.desktopFile.isEmpty() ? appId.toLower() : QFileInfo(app.desktopFile).completeBaseName();
    app.name = app.key;

    XdgDesktopFile file;
    if (!app.desktopFile.isEmpty() && file.load(app.desktopFile)) {
        app.name = file.name();
        app.icon = file.icon();
    }
    cache.insert(appId, app);
    return app;
}

void Docky::refresh()
{
    QHash<QString, QList<Window>> groups;
    QHash<QString, App> apps;
    QStringList running;

    const auto windows = backend->windows();
    for (const Window &w : windows) {
        if (currentOnly && !w.onDesktop)
            continue;
        const App app = resolve(w.appId);
        if (!groups.contains(app.key)) {
            running.append(app.key);
            apps.insert(app.key, app);
        }
        groups[app.key].append(w);
    }
    for (const QString &key : std::as_const(pinned))
        apps.insert(key, resolve(key));

    // A closed, unpinned application loses its place, so it counts as new next time.
    // All desktops are checked: switching desktops must not reorder the dock.
    QSet<QString> open;
    for (const Window &w : windows)
        open.insert(resolve(w.appId).key);
    order.removeIf([&](const QString &key) { return !pinned.contains(key) && !open.contains(key); });

    // New applications always go last.
    const QStringList wanted = showRunning ? pinned + running : pinned;
    for (const QString &key : wanted)
        if (!order.contains(key))
            order.append(key);

    QHash<QString, AppButton *> old;
    for (AppButton *b : std::as_const(buttons))
        old.insert(b->id, b);

    const int size = baseSize();
    QList<AppButton *> next;
    for (const QString &key : std::as_const(order)) {
        if (!pinned.contains(key) && !(showRunning && groups.contains(key)))
            continue;
        const QList<Window> all = groups.value(key);
        QList<QList<Window>> parts;
        if (grouped || all.size() < 2)
            parts.append(all);
        else
            for (const Window &w : all)
                parts.append(QList<Window>{w});

        for (const QList<Window> &part : std::as_const(parts)) {
        const QString id = grouped || part.isEmpty()
            ? key : key + QLatin1Char('\n') + QString::number(part.first().id);
        AppButton *b = old.take(id);
        if (!b)
            b = createButton(apps.value(key));
        b->id = id;
        b->app = apps.value(key);
        b->windows = part;

        QIcon icon = b->app.icon;
        if (icon.isNull() && !b->windows.isEmpty())
            icon = b->windows.first().icon;
        if (icon.isNull())
            icon = QIcon::fromTheme(key, QIcon::fromTheme(QStringLiteral("application-x-executable")));
        if (b->icon().cacheKey() != icon.cacheKey())
            b->setIcon(icon);
        if (b->iconSize() != QSize(size, size))
            b->setIconSize({size, size});
        b->setToolTip(previews && !b->windows.isEmpty() ? QString() : b->app.name);
        applyLayout(b, size);
        b->update();
        next.append(b);
        }
    }

    for (AppButton *b : std::as_const(old)) {
        layout->removeWidget(b);
        b->hide();
        b->deleteLater();
    }
    if (next != buttons) {
        for (int i = 0; i < next.size(); ++i)
            if (layout->indexOf(next[i]) != i)
                layout->insertWidget(i, next[i]);
        buttons = next;
    }
    if (layout->indexOf(addButton) != next.size()) {
        for (QWidget *w : {static_cast<QWidget *>(addButton), static_cast<QWidget *>(separator),
                           static_cast<QWidget *>(downloadsButton), static_cast<QWidget *>(trashButton)})
            layout->addWidget(w);
    }
    addButton->setIconSize({size, size});
    addButton->setVisible(next.isEmpty() || showAdd);
    updateExtras();

    // An open window list follows the windows that are closed meanwhile.
    if (popup) {
        auto *owner = static_cast<AppButton *>(popup->parentWidget());
        if (!next.contains(owner))
            popup->close();
        else if (syncWindowList(popup, owner->windows))
            popup->setGeometry(calculatePopupWindowPos(popup->size()));
    }
}

int Docky::thickness() const
{
    const QRect area = panel()->globalGeometry();
    return panel()->isHorizontal() ? area.height() : area.width();
}

// In dock mode the icons rest smaller than the panel, to leave room to grow.
int Docky::baseSize() const
{
    const int size = iconSize > 0 ? iconSize : panel()->iconSize();
    return dock && zoom > 100 ? qMax(16, qMin(size, (thickness() - 8) * 100 / zoom)) : size;
}

void Docky::magnify(const QPoint &cursor)
{
    if (!dock || zoom <= 100)
        return;
    const int base = baseSize();
    const int top = qMax(base, qMin(base * zoom / 100, thickness() - 8));
    const bool horizontal = panel()->isHorizontal();
    const double reach = base * 2.5;
    QList<QToolButton *> all(buttons.begin(), buttons.end());
    all << addButton << downloadsButton << trashButton;
    for (QToolButton *b : std::as_const(all)) {
        const QPoint delta = cursor - b->mapToGlobal(b->rect().center());
        const double distance = qAbs(horizontal ? delta.x() : delta.y());
        const double weight = distance < reach ? 0.5 * (1 + std::cos(M_PI * distance / reach)) : 0;
        const int size = base + qRound((top - base) * weight);
        b->setIconSize({size, size});
        if (uniform && horizontal)
            b->setFixedWidth(size + 8);
        else if (uniform)
            b->setFixedHeight(size + 8);
    }
}

void Docky::resetZoom()
{
    if (dock && !container->rect().contains(container->mapFromGlobal(QCursor::pos())))
        timer.start();
}

void Docky::updateExtras()
{
    const bool horizontal = panel()->isHorizontal();
    const int size = baseSize();
    const bool trash = dock && showTrash;
    const bool downloads = dock && showDownloads;
    separator->setVisible(trash || downloads);
    separator->setFrameShape(horizontal ? QFrame::VLine : QFrame::HLine);
    separator->setFrameShadow(QFrame::Sunken);
    trashButton->setVisible(trash);
    downloadsButton->setVisible(downloads);
    for (QToolButton *b : {addButton, downloadsButton, trashButton}) {
        b->setIconSize({size, size});
        b->setMinimumSize(0, 0);
        b->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
        b->setSizePolicy(horizontal ? QSizePolicy::Fixed : QSizePolicy::Expanding,
                         horizontal ? QSizePolicy::Expanding : QSizePolicy::Fixed);
        if (uniform && horizontal)
            b->setFixedWidth(size + 8);
        else if (uniform)
            b->setFixedHeight(size + 8);
    }
    const QString sheet = dock && dockBackground
        ? QStringLiteral("#DockyDock { background: rgba(128,128,128,60); border: 1px solid rgba(255,255,255,50); border-radius: 12px; }")
        : QString();
    if (container->styleSheet() != sheet)
        container->setStyleSheet(sheet);
    const int pad = dock && dockBackground ? 4 : 0;
    layout->setContentsMargins(horizontal ? pad : 0, horizontal ? 0 : pad, horizontal ? pad : 0, horizontal ? 0 : pad);
}

void Docky::updateTrash()
{
    const bool full = !trashIsEmpty();
    trashButton->setIcon(QIcon::fromTheme(full ? QStringLiteral("user-trash-full") : QStringLiteral("user-trash")));
    trashButton->setToolTip(tr("Trash"));
}

void Docky::showTrashMenu()
{
    auto *menu = new QMenu(trashButton);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->addAction(QIcon::fromTheme(QStringLiteral("document-open")), tr("Open"), this, [] { openTrash(); });
    QAction *empty = menu->addAction(QIcon::fromTheme(QStringLiteral("edit-delete")), tr("Empty trash"),
                                     this, [this] { emptyTrash(); });
    empty->setEnabled(!trashIsEmpty());
    menu->addSeparator();
    menu->addAction(QIcon::fromTheme(QStringLiteral("preferences-system")), tr("Settings"), this, [this] {
        if (!dialog)
            configureDialog();
        dialog->show();
        dialog->activateWindow();
    });
    willShowWindow(menu);
    menu->popup(calculatePopupWindowPos(menu->sizeHint()).topLeft());
}

void Docky::emptyTrash()
{
    if (QMessageBox::question(nullptr, tr("Empty trash"),
                              tr("Permanently delete everything in the trash?"),
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;
    if (!purgeTrash())
        QMessageBox::warning(nullptr, tr("Empty trash"), tr("Some files could not be deleted."));
    updateTrash();
}

// Fills the panel across its thickness so the icon stays centred, and sets the title.
void Docky::applyLayout(AppButton *button, int size)
{
    const bool horizontal = panel()->isHorizontal();
    const int across = panel()->globalGeometry().width();
    button->setSizePolicy(horizontal ? QSizePolicy::Fixed : QSizePolicy::Expanding,
                          horizontal ? QSizePolicy::Expanding : QSizePolicy::Fixed);

    // Vertical panel: 0 = automatic, 1 = beside the icon, 2 = under the icon.
    bool under = false;
    if (!horizontal)
        under = verticalTitle == 2 || (verticalTitle == 0 && across < size + 80);
    const int room = horizontal ? titleWidth - size - 16
                                : under ? across - 8 : across - size - 16;

    Qt::ToolButtonStyle look = Qt::ToolButtonIconOnly;
    QString text;
    if (showTitles && !dock && !button->windows.isEmpty() && room >= 24) {
        const int count = button->windows.size();
        text = count == 1 ? button->windows.first().title : button->app.name;
        if (count > 1 && style.badge)
            text.prepend(QStringLiteral("(%1) ").arg(count));
        text = button->fontMetrics().elidedText(text, Qt::ElideRight, room).replace('&', QLatin1String("&&"));
        look = under ? Qt::ToolButtonTextUnderIcon : Qt::ToolButtonTextBesideIcon;
    }
    button->setToolButtonStyle(look);
    button->setText(text);
    button->setMouseTracking(true);

    button->setMinimumSize(0, 0);
    button->setMaximumSize(horizontal ? QWIDGETSIZE_MAX : across, QWIDGETSIZE_MAX);
    if (uniform && horizontal)
        button->setFixedWidth(text.isEmpty() ? size + 8 : titleWidth);
    else if (uniform)
        button->setFixedHeight(!text.isEmpty() && under ? size + button->fontMetrics().height() + 10 : size + 8);
    if (!text.isEmpty() && !previews)
        button->setToolTip(button->windows.size() == 1 ? button->windows.first().title : button->app.name);
}

AppButton *Docky::createButton(const App &app)
{
    auto *b = new AppButton(app, panel(), &style, container);
    b->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(b, &QToolButton::clicked, this, [this, b] { clicked(b); });
    connect(b, &QWidget::customContextMenuRequested, this, [this, b] { showMenu(b); });
    connect(b, &AppButton::middleClicked, this, [this, b] {
        const int action = settings()->value(QStringLiteral("middleClick"), 0).toInt();
        if (action == 0)
            launch(b->app);
        else if (action == 1)
            for (const Window &w : std::as_const(b->windows))
                backend->close(w.id);
    });
    connect(b, &AppButton::stepped, this, [this, b](int delta) {
        if (settings()->value(QStringLiteral("wheel"), true).toBool())
            cycle(b, delta);
    });
    b->setAcceptDrops(true);
    b->installEventFilter(this);
    return b;
}

void Docky::clicked(AppButton *button)
{
    if (button->windows.isEmpty())
        launch(button->app);
    else if (button->windows.size() > 1) {
        if (settings()->value(QStringLiteral("groupClick"), 0).toInt() == 1)
            cycle(button, 1);
        else
            showWindows(button);
    }
    else if (const Window w = button->windows.first(); w.active && !w.minimized)
        backend->minimize(w.id);
    else
        backend->activate(w.id);
}

void Docky::cycle(AppButton *button, int delta)
{
    const int count = button->windows.size();
    if (!count)
        return;
    int current = -1;
    for (int i = 0; i < count; ++i)
        if (button->windows[i].active)
            current = i;
    const int next = current < 0 ? 0 : (current + delta + count) % count;
    backend->activate(button->windows[next].id);
}

void Docky::launch(const App &app)
{
    XdgDesktopFile file;
    if (!app.desktopFile.isEmpty() && file.load(app.desktopFile))
        file.startDetached();
}

void Docky::showWindows(AppButton *button, bool hover)
{
    showTimer.stop();
    hideTimer.stop();
    if (popup)
        popup->close();
    popup = createWindowList(backend, button->windows, button->icon(), previews,
                             hover ? Qt::ToolTip : Qt::Popup, button, previewWidth);
    popup->installEventFilter(this);
    willShowWindow(popup);
    popup->setGeometry(calculatePopupWindowPos(popup->size()));
    popup->show();
}

void Docky::showMenu(AppButton *button)
{
    auto *menu = new QMenu(button);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    const App app = button->app;
    const QList<Window> windows = button->windows;
    const auto icon = [](const char *name) { return QIcon::fromTheme(QLatin1String(name)); };

    if (!windows.isEmpty())
        menu->addAction(icon("view-list-details"), tr("Windows"), this, [this, button = QPointer<AppButton>(button)] {
            if (button)
                showWindows(button);
        });

    {
        menu->addSeparator();
        XdgDesktopFile file;
        if (!app.desktopFile.isEmpty() && file.load(app.desktopFile)) {
            menu->addAction(icon("window-new"), tr("New window"), this, [this, app] { launch(app); });
            const auto actions = file.actions();
            for (const QString &name : actions)
                menu->addAction(file.actionIcon(name), file.actionName(name), this, [app, name] {
                    XdgDesktopFile f;
                    if (f.load(app.desktopFile))
                        f.actionActivate(name, {});
                });
            menu->addSeparator();
        }
        const bool isPinned = pinned.contains(app.key);
        if (isPinned || !app.desktopFile.isEmpty())
            menu->addAction(icon(isPinned ? "window-unpin" : "window-pin"), isPinned ? tr("Unpin") : tr("Pin"), this, [this, app, isPinned] {
                if (isPinned)
                    pinned.removeAll(app.key);
                else
                    pinned.append(app.key);
                savePinned();
            });
        if (!windows.isEmpty())
            menu->addAction(icon("window-close"), windows.size() > 1 ? tr("Close all") : tr("Close"), this, [this, windows] {
                for (const Window &w : windows)
                    backend->close(w.id);
            });
    }

    {
        menu->addSeparator();
        menu->addAction(icon("preferences-system"), tr("Settings"), this, [this] {
            if (!dialog)
                configureDialog();
            dialog->show();
            dialog->activateWindow();
        });
    }

    willShowWindow(menu);
    menu->popup(calculatePopupWindowPos(menu->sizeHint()).topLeft());
}

void Docky::savePinned()
{
    settings()->setValue(QStringLiteral("pinned"), pinned);
    settings()->setValue(QStringLiteral("order"), order);
    if (dialog)
        dialog->loadPinned();
    refresh();
}

void Docky::load()
{
    const auto get = [this](const char *key, const QVariant &def) {
        return settings()->value(QLatin1String(key), def);
    };
    style.indicator = get("indicator", 0).toInt();
    style.thickness = get("thickness", 3).toInt();
    style.edge = get("edge", 0).toInt();
    style.highlight = get("highlight", 0).toInt();
    style.active = QColor(get("color", QString()).toString());
    style.inactive = QColor(get("inactiveColor", QString()).toString());
    style.badge = get("badge", true).toBool();
    style.locked = get("locked", false).toBool();
    iconSize = get("iconSize", 0).toInt();
    showRunning = get("showRunning", true).toBool();
    currentOnly = get("currentDesktop", false).toBool();
    showAdd = get("addButton", true).toBool();
    previews = get("previews", true).toBool();
    grouped = get("group", true).toBool();
    showTitles = get("showTitles", false).toBool();
    titleWidth = get("titleWidth", 200).toInt();
    verticalTitle = get("verticalTitle", 0).toInt();
    uniform = get("uniform", true).toBool();
    dock = get("dock", false).toBool();
    dockBackground = get("dockBackground", true).toBool();
    showTrash = get("trash", true).toBool();
    showDownloads = get("downloads", true).toBool();
    zoom = get("zoom", 150).toInt();
    previewWidth = get("previewWidth", 240).toInt();
    layout->setSpacing(get("spacing", 2).toInt());

    pinned = get("pinned", QStringList()).toStringList();
    int next = 0;
    for (QString &key : order)
        if (pinned.contains(key) && next < pinned.size())
            key = pinned.at(next++);
    order.removeDuplicates();
    updateTrash();
    refresh();
}

void Docky::pin(const QStringList &keys, const QString &target)
{
    int at = pinned.indexOf(target);
    if (at < 0)
        at = pinned.size();
    for (const QString &key : keys) {
        const int from = pinned.indexOf(key);
        if (from >= 0)
            pinned.removeAt(from);
        pinned.insert(qMin(at++, int(pinned.size())), key);
        order.removeAll(key);
        const int slot = order.indexOf(target);
        order.insert(slot < 0 ? order.size() : slot, key);
    }
    sortPinned();
    savePinned();
}

QDialog *Docky::configureDialog()
{
    dialog = new ConfigDialog(settings());
    connect(dialog, &ConfigDialog::changed, this, &Docky::load);
    return dialog;
}

bool Docky::eventFilter(QObject *watched, QEvent *event)
{
    const auto type = event->type();
    if (type == QEvent::MouseMove)
        magnify(static_cast<QMouseEvent *>(event)->globalPosition().toPoint());
    else if (type == QEvent::Leave)
        QTimer::singleShot(100, this, [this] { resetZoom(); });
    if (watched == trashButton && (type == QEvent::DragEnter || type == QEvent::DragMove || type == QEvent::Drop)) {
        auto *drop = static_cast<QDropEvent *>(event);
        QStringList paths;
        const auto urls = drop->mimeData()->urls();
        for (const QUrl &url : urls)
            if (url.isLocalFile())
                paths.append(url.toLocalFile());
        if (paths.isEmpty())
            return false;
        // Accept as a copy so the drag source never deletes the file on its own.
        drop->setDropAction(Qt::CopyAction);
        drop->accept();
        if (type == QEvent::Drop) {
            for (const QString &path : std::as_const(paths))
                if (!QFile::moveToTrash(path))
                    QMessageBox::warning(nullptr, tr("Trash"), tr("Could not move to trash: %1").arg(path));
            updateTrash();
        }
        return true;
    }
    auto *hoveredButton = qobject_cast<AppButton *>(watched);
    const bool onPopup = popup && watched == popup;
    if (type == QEvent::Enter && (hoveredButton || onPopup)) {
        hideTimer.stop();
        if (hoveredButton && previews) {
            if (popup && popup->parentWidget() != hoveredButton)
                popup->close();
            hovered = hoveredButton;
            if (!popup)
                showTimer.start();
        }
    } else if (type == QEvent::Leave && (hoveredButton || onPopup)) {
        showTimer.stop();
        hideTimer.start();
    } else if (type == QEvent::MouseButtonPress && hoveredButton) {
        showTimer.stop();
        if (popup)
            popup->close();
    }
    if (type != QEvent::DragEnter && type != QEvent::DragMove && type != QEvent::Drop)
        return QObject::eventFilter(watched, event);

    auto *drop = static_cast<QDropEvent *>(event);
    const QMimeData *data = drop->mimeData();
    auto *button = qobject_cast<AppButton *>(watched);
    const QString target = button ? button->app.key : QString();

    if (data->hasFormat(Mime)) {
        drop->setDropAction(Qt::MoveAction);
        drop->accept();
        if (button) {
            const QPointF pos = drop->position();
            const bool after = panel()->isHorizontal() ? pos.x() > button->width() / 2.0
                                                       : pos.y() > button->height() / 2.0;
            move(QString::fromUtf8(data->data(Mime)), target, after);
        }
        return true;
    }

    QStringList keys;
    const auto urls = data->urls();
    for (const QUrl &url : urls) {
        const QString path = url.toLocalFile();
        if (!path.endsWith(QStringLiteral(".desktop")))
            continue;
        const QString key = QFileInfo(path).completeBaseName();
        keys.append(findDesktopFile(key).isEmpty() ? path : key);
    }
    if (keys.isEmpty())
        return false;

    drop->setDropAction(Qt::CopyAction);
    drop->accept();
    if (type == QEvent::Drop)
        pin(keys, target);
    return true;
}

void Docky::move(const QString &source, const QString &target, bool after)
{
    const int from = order.indexOf(source);
    int to = order.indexOf(target);
    if (from < 0 || to < 0 || from == to)
        return;
    to += after;
    if (from < to)
        --to;
    if (from == to)
        return;
    order.move(from, to);
    sortPinned();
    savePinned();
}

void Docky::sortPinned()
{
    QStringList sorted;
    for (const QString &key : std::as_const(order))
        if (pinned.contains(key))
            sorted.append(key);
    pinned = sorted;
}
