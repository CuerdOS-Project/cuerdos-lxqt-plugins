#pragma once

#include "pluginsettings.h"

#include <QDialog>
#include <QListWidget>

QStringList pickApps(QWidget *parent);

class ConfigDialog : public QDialog
{
    Q_OBJECT
public:
    explicit ConfigDialog(PluginSettings *settings);
    void loadPinned();

signals:
    void changed();

protected:
    void hideEvent(QHideEvent *event) override;

private:
    void savePinned();

    PluginSettings *settings;
    QListWidget *list;
};
