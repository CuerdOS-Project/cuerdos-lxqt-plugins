#pragma once

#include "backend.h"

#include <QFrame>

QFrame *createWindowList(Backend *backend, const QList<Window> &windows, const QIcon &icon,
                         bool previews, Qt::WindowType type, QWidget *parent, int width);

// Drops the cards of windows that no longer exist and shrinks the popup to fit.
// Returns true if its size changed.
bool syncWindowList(QFrame *popup, const QList<Window> &windows);
