#include "config.h"

#include <XdgDesktopFile>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDirIterator>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTabWidget>
#include <QVBoxLayout>

QStringList pickApps(QWidget *parent)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(QObject::tr("Add applications"));
    dialog.resize(360, 460);

    auto *layout = new QVBoxLayout(&dialog);
    auto *search = new QLineEdit;
    search->setPlaceholderText(QObject::tr("Search"));
    auto *apps = new QListWidget;
    apps->setSelectionMode(QAbstractItemView::MultiSelection);
    auto *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout->addWidget(search);
    layout->addWidget(apps);
    layout->addWidget(box);

    QStringList seen;
    const auto dirs = QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation);
    for (const QString &dir : dirs) {
        QDirIterator it(dir, {QStringLiteral("*.desktop")}, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString path = it.next();
            const QString key = it.fileInfo().completeBaseName();
            if (seen.contains(key))
                continue;
            seen.append(key);
            XdgDesktopFile file;
            if (!file.load(path) || file.value(QStringLiteral("NoDisplay")).toBool()
                || file.value(QStringLiteral("Hidden")).toBool())
                continue;
            auto *item = new QListWidgetItem(file.icon(), file.name(), apps);
            item->setData(Qt::UserRole, key);
        }
    }
    apps->sortItems();

    QObject::connect(search, &QLineEdit::textChanged, apps, [apps](const QString &text) {
        for (int i = 0; i < apps->count(); ++i)
            apps->item(i)->setHidden(!apps->item(i)->text().contains(text, Qt::CaseInsensitive));
    });
    QObject::connect(apps, &QListWidget::itemDoubleClicked, &dialog, &QDialog::accept);
    QObject::connect(box, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(box, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    search->setFocus();

    QStringList keys;
    if (dialog.exec() == QDialog::Accepted) {
        const auto selected = apps->selectedItems();
        for (const auto *item : selected)
            keys.append(item->data(Qt::UserRole).toString());
    }
    return keys;
}

ConfigDialog::ConfigDialog(PluginSettings *settings)
    : settings(settings), list(new QListWidget)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(tr("Docky settings"));
    auto *layout = new QVBoxLayout(this);
    auto *tabs = new QTabWidget;
    layout->addWidget(tabs);

    const auto page = [&](const QString &title) {
        auto *widget = new QWidget;
        tabs->addTab(widget, title);
        return new QFormLayout(widget);
    };
    const auto store = [this](const QString &key, const QVariant &value) {
        this->settings->setValue(key, value);
        emit changed();
    };
    const auto spin = [&](QFormLayout *form, const QString &label, const QString &key, int min, int max, int def) {
        auto *box = new QSpinBox;
        box->setRange(min, max);
        box->setValue(settings->value(key, def).toInt());
        form->addRow(label, box);
        connect(box, &QSpinBox::valueChanged, this, [store, key](int v) { store(key, v); });
        return box;
    };
    const auto combo = [&](QFormLayout *form, const QString &label, const QString &key, const QStringList &items) {
        auto *box = new QComboBox;
        box->addItems(items);
        box->setCurrentIndex(settings->value(key, 0).toInt());
        form->addRow(label, box);
        connect(box, &QComboBox::currentIndexChanged, this, [store, key](int v) { store(key, v); });
    };
    const auto check = [&](QFormLayout *form, const QString &label, const QString &key, bool def) {
        auto *box = new QCheckBox(label);
        box->setChecked(settings->value(key, def).toBool());
        form->addRow(box);
        connect(box, &QCheckBox::toggled, this, [store, key](bool v) { store(key, v); });
    };
    const auto color = [&](QFormLayout *form, const QString &label, const QString &key, QPalette::ColorRole role) {
        auto *custom = new QCheckBox(tr("Custom"));
        auto *pick = new QPushButton;
        const auto show = [this, custom, pick, key, role] {
            const QColor c(this->settings->value(key).toString());
            QPixmap swatch(48, 16);
            swatch.fill(c.isValid() ? c : palette().color(role));
            pick->setIcon(swatch);
            pick->setIconSize(swatch.size());
            pick->setEnabled(c.isValid());
            custom->setChecked(c.isValid());
        };
        show();
        auto *row = new QHBoxLayout;
        row->addWidget(custom);
        row->addWidget(pick);
        row->addStretch();
        form->addRow(label, row);
        connect(custom, &QCheckBox::clicked, this, [this, store, show, key, role](bool on) {
            store(key, on ? palette().color(role).name() : QString());
            show();
        });
        connect(pick, &QPushButton::clicked, this, [this, store, show, key] {
            const QColor c = QColorDialog::getColor(QColor(this->settings->value(key).toString()), this);
            if (c.isValid()) {
                store(key, c.name());
                show();
            }
        });
    };

    auto *look = page(tr("Appearance"));
    spin(look, tr("Icon size"), QStringLiteral("iconSize"), 0, 128, 0)->setSpecialValueText(tr("Panel default"));
    spin(look, tr("Spacing"), QStringLiteral("spacing"), 0, 32, 2);
    combo(look, tr("Indicator"), QStringLiteral("indicator"),
          {tr("Bars"), tr("Dots"), tr("None"), tr("Line"), tr("Segments"), tr("Squares"), tr("Diamonds")});
    spin(look, tr("Thickness"), QStringLiteral("thickness"), 2, 8, 3);
    combo(look, tr("Position"), QStringLiteral("edge"), {tr("Panel edge"), tr("Opposite edge")});
    combo(look, tr("Active highlight"), QStringLiteral("highlight"), {tr("None"), tr("Background"), tr("Border")});
    color(look, tr("Active color"), QStringLiteral("color"), QPalette::Highlight);
    color(look, tr("Inactive color"), QStringLiteral("inactiveColor"), QPalette::WindowText);

    auto *titles = page(tr("Titles"));
    check(titles, tr("Show window titles"), QStringLiteral("showTitles"), false);
    check(titles, tr("Group windows by application"), QStringLiteral("group"), true);
    spin(titles, tr("Maximum width (horizontal panel)"), QStringLiteral("titleWidth"), 80, 500, 200);
    combo(titles, tr("Title on vertical panel"), QStringLiteral("verticalTitle"),
          {tr("Automatic"), tr("Beside the icon"), tr("Under the icon")});

    check(titles, tr("Same size for all buttons"), QStringLiteral("uniform"), true);
    spin(titles, tr("Preview size"), QStringLiteral("previewWidth"), 120, 480, 240);

    auto *dockPage = page(tr("Dock"));
    check(dockPage, tr("Dock mode (hides titles)"), QStringLiteral("dock"), false);
    spin(dockPage, tr("Zoom on hover"), QStringLiteral("zoom"), 100, 200, 150)->setSuffix(QStringLiteral(" %"));
    check(dockPage, tr("Rounded background"), QStringLiteral("dockBackground"), true);
    check(dockPage, tr("Show trash"), QStringLiteral("trash"), true);
    check(dockPage, tr("Show downloads folder"), QStringLiteral("downloads"), true);

    auto *behavior = page(tr("Behavior"));
    combo(behavior, tr("Middle click"), QStringLiteral("middleClick"), {tr("New window"), tr("Close"), tr("Nothing")});
    combo(behavior, tr("Click on group"), QStringLiteral("groupClick"), {tr("Window list"), tr("Cycle windows")});
    check(behavior, tr("Show unpinned applications"), QStringLiteral("showRunning"), true);
    check(behavior, tr("Cycle windows with the wheel"), QStringLiteral("wheel"), true);
    check(behavior, tr("Show previews on hover"), QStringLiteral("previews"), true);
    check(behavior, tr("Show window count"), QStringLiteral("badge"), true);
    check(behavior, tr("Lock icon positions"), QStringLiteral("locked"), false);
    check(behavior, tr("Current desktop only (Xorg)"), QStringLiteral("currentDesktop"), false);
    check(behavior, tr("Show add button"), QStringLiteral("addButton"), true);

    auto *appsPage = new QWidget;
    tabs->addTab(appsPage, tr("Applications"));
    auto *apps = new QVBoxLayout(appsPage);
    list->setDragDropMode(QAbstractItemView::InternalMove);
    apps->addWidget(list);
    auto *row = new QHBoxLayout;
    auto *add = new QPushButton(tr("Add"));
    auto *remove = new QPushButton(tr("Remove"));
    row->addWidget(add);
    row->addWidget(remove);
    row->addStretch();
    apps->addLayout(row);

    auto *about = new QLabel(QStringLiteral("<h2>Docky 1.1</h2><p>%1</p><p>Qt %2</p>")
                                 .arg(tr("Application dock and taskbar for the LXQt panel."), QLatin1String(qVersion())));
    about->setAlignment(Qt::AlignCenter);
    about->setWordWrap(true);
    tabs->addTab(about, tr("About"));

    auto *buttons = new QDialogButtonBox;
    auto *close = buttons->addButton(tr("Close"), QDialogButtonBox::RejectRole);
    layout->addWidget(buttons);

    add->setIcon(QIcon::fromTheme(QStringLiteral("list-add")));
    connect(add, &QPushButton::clicked, this, [this] {
        QStringList pinned = this->settings->value(QStringLiteral("pinned")).toStringList();
        pinned += pickApps(this);
        pinned.removeDuplicates();
        this->settings->setValue(QStringLiteral("pinned"), pinned);
        loadPinned();
        emit changed();
    });
    remove->setIcon(QIcon::fromTheme(QStringLiteral("list-remove")));
    connect(remove, &QPushButton::clicked, this, [this] {
        delete list->currentItem();
        savePinned();
    });
    connect(list->model(), &QAbstractItemModel::rowsMoved, this, &ConfigDialog::savePinned);
    close->setIcon(QIcon::fromTheme(QStringLiteral("window-close")));
    connect(close, &QPushButton::clicked, this, &QDialog::close);

    loadPinned();
    resize(settings->value(QStringLiteral("dialogSize"), QSize(620, 520)).toSize());
}

void ConfigDialog::hideEvent(QHideEvent *event)
{
    settings->setValue(QStringLiteral("dialogSize"), size());
    QDialog::hideEvent(event);
}

void ConfigDialog::loadPinned()
{
    list->clear();
    const auto pinned = settings->value(QStringLiteral("pinned")).toStringList();
    for (const QString &key : pinned) {
        XdgDesktopFile file;
        const bool found = file.load(key.startsWith('/') ? key : key + QStringLiteral(".desktop"));
        auto *item = new QListWidgetItem(found ? file.name() : key, list);
        if (found)
            item->setIcon(file.icon());
        item->setData(Qt::UserRole, key);
    }
}

void ConfigDialog::savePinned()
{
    QStringList pinned;
    for (int i = 0; i < list->count(); ++i)
        pinned.append(list->item(i)->data(Qt::UserRole).toString());
    settings->setValue(QStringLiteral("pinned"), pinned);
    emit changed();
}
