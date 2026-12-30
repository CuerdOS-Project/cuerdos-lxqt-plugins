#include "trash.h"

#include <QDir>
#include <QProcess>
#include <QStandardPaths>

// Home trash only; trash folders on other drives are left alone.
static QString root()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/Trash");
}

static const QDir::Filters All = QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot;

QString trashFiles()
{
    return root() + QStringLiteral("/files");
}

bool trashIsEmpty()
{
    return QDir(trashFiles()).isEmpty(All);
}

bool purgeTrash()
{
    bool ok = true;
    const auto entries = QDir(trashFiles()).entryInfoList(All);
    for (const QFileInfo &entry : entries) {
        // A link is removed itself; its target is never touched.
        const bool removed = entry.isDir() && !entry.isSymLink()
            ? QDir(entry.filePath()).removeRecursively()
            : QFile::remove(entry.filePath());
        if (removed)
            QFile::remove(root() + QStringLiteral("/info/") + entry.fileName() + QStringLiteral(".trashinfo"));
        ok &= removed;
    }
    return ok;
}

void openTrash()
{
    const QString manager = QStandardPaths::findExecutable(QStringLiteral("pcmanfm-qt"));
    if (!manager.isEmpty())
        QProcess::startDetached(manager, {QStringLiteral("trash:///")});
    else
        QProcess::startDetached(QStringLiteral("xdg-open"), {trashFiles()});
}
