#include "popup.h"

#include <QBoxLayout>
#include <QGridLayout>
#include <QPointer>
#include <QScrollArea>
#include <QScreen>
#include <QStyle>
#include <QToolButton>

#include <algorithm>

static void fitToContent(QFrame *popup)
{
    auto *content = popup->findChild<QScrollArea *>()->widget();
    content->layout()->activate();
    const QSize hint = content->sizeHint();
    const int limit = popup->parentWidget()->screen()->availableGeometry().height() * 2 / 3;
    const bool scrolls = hint.height() + 4 > limit;
    const int bar = scrolls ? popup->style()->pixelMetric(QStyle::PM_ScrollBarExtent) : 0;
    popup->resize(hint.width() + bar + 4, qMin(hint.height() + 4, limit));
}

bool syncWindowList(QFrame *popup, const QList<Window> &windows)
{
    auto *content = popup->findChild<QScrollArea *>()->widget();
    const auto cards = content->findChildren<QWidget *>(QStringLiteral("card"), Qt::FindDirectChildrenOnly);
    int left = cards.size();
    for (QWidget *card : cards) {
        const quintptr id = card->property("window").toULongLong();
        if (std::none_of(windows.begin(), windows.end(), [id](const Window &w) { return w.id == id; })) {
            delete card;
            --left;
        }
    }
    if (left == cards.size())
        return false;
    if (!left) {
        popup->close();
        return false;
    }
    fitToContent(popup);
    return true;
}

QFrame *createWindowList(Backend *backend, const QList<Window> &windows, const QIcon &icon,
                         bool previews, Qt::WindowType type, QWidget *parent, int width)
{
    auto *popup = new QFrame(parent, type);
    popup->setAttribute(Qt::WA_DeleteOnClose);
    popup->setFrameShape(QFrame::StyledPanel);

    auto *content = new QWidget;
    auto *rows = new QVBoxLayout(content);
    rows->setContentsMargins(4, 4, 4, 4);

    for (const Window &w : windows) {
        auto *card = new QWidget;
        card->setObjectName(QStringLiteral("card"));
        card->setProperty("window", qulonglong(w.id));
        auto *grid = new QGridLayout(card);
        grid->setContentsMargins(0, 0, 0, 0);

        auto *title = new QToolButton;
        title->setAutoRaise(true);
        title->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        title->setIcon(icon);
        title->setText(title->fontMetrics().elidedText(w.title, Qt::ElideRight, width - 20).replace('&', "&&"));
        title->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

        auto *close = new QToolButton;
        close->setAutoRaise(true);
        close->setIcon(QIcon::fromTheme(QStringLiteral("window-close"),
                                        popup->style()->standardIcon(QStyle::SP_TitleBarCloseButton)));
        close->setToolTip(QObject::tr("Close window"));
        grid->addWidget(title, 0, 0);
        grid->addWidget(close, 0, 1);

        const auto activate = [popup, backend, id = w.id] {
            backend->activate(id);
            popup->close();
        };
        QObject::connect(title, &QToolButton::clicked, popup, activate);
        // Raise first, so a confirmation asked by the application is in sight.
        // The dock drops the window only once the system reports it closed.
        QObject::connect(close, &QToolButton::clicked, popup, [popup, backend, id = w.id] {
            backend->activate(id);
            backend->close(id);
            popup->close();
        });

        if (previews) {
            auto *thumb = new QToolButton;
            thumb->setAutoRaise(true);
            thumb->setIconSize({width, width * 9 / 16});
            thumb->setIcon(icon);
            grid->addWidget(thumb, 1, 0, 1, 2, Qt::AlignCenter);
            QObject::connect(thumb, &QToolButton::clicked, popup, activate);
            backend->capture(w, [target = QPointer<QToolButton>(thumb), width](const QImage &image) {
                if (target && !image.isNull())
                    target->setIcon(QPixmap::fromImage(
                        image.scaled(width, width * 9 / 16, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
            });
        }
        rows->addWidget(card);
    }

    auto *scroll = new QScrollArea;
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setWidget(content);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *layout = new QVBoxLayout(popup);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(scroll);

    fitToContent(popup);
    return popup;
}
