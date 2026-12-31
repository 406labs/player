#include "Startup.h"
#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QDropEvent>
#include <QEventLoop>
#include <QMimeData>
#include <QQuickWindow>
#include <QTimer>
#include <QUrl>

Startup::Startup(QQuickWindow &window) : window(window) {}

bool Startup::open(const std::function<bool()> &wanted, const std::function<void()> &show, const std::function<bool()> &ready) {
    constexpr auto flags = QEventLoop::ExcludeUserInputEvents;
    int pictures = 0;
    bool done = false;
    // A window on another desktop, or behind others, may never draw.
    QDeadlineTimer patience(QDeadlineTimer::Forever);
    // Quitting has no effect outside a loop. On macOS it would even end the program without cleaning up.
    QEventLoop loop;
    const auto look = [&] {
        if (leaving) return loop.quit();
        const bool showing = window.isVisible();
        if (!showing && wanted()) {
            window.installEventFilter(this);
            patience.setRemainingTime(100);
            show();
        } else if ((showing && pictures > 1) || ((!showing || patience.hasExpired()) && ready())) {
            done = true;
            loop.quit();
        }
    };
    QCoreApplication::instance()->installEventFilter(this);
    // A file opened from Finder arrives with the first events, before the window shows.
    QCoreApplication::processEvents(flags);
    // The first picture can be lost while the window opens.
    connect(&window, &QQuickWindow::frameSwapped, &loop, [&] {
        if (++pictures < 2) window.update();
        look();
    });
    QTimer timer;
    connect(&timer, &QTimer::timeout, &loop, look);
    timer.start(2);
    loop.exec(flags);
    QCoreApplication::instance()->removeEventFilter(this);
    // Someone who quit before this, such as at a question, ends the loop at once.
    return done && !leaving;
}

void Startup::handOver() {
    connect(&window, &QQuickWindow::frameSwapped, this, [this] { window.removeEventFilter(this); }, Qt::SingleShotConnection);
}

bool Startup::eventFilter(QObject *object, QEvent *event) {
    if (event->type() == QEvent::Quit) leaving = true;
    if (object != &window) return false;
    switch (event->type()) {
    case QEvent::Close:
        leaving = true;
        return false;
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonDblClick:
    case QEvent::MouseButtonRelease:
    case QEvent::TouchBegin:
    case QEvent::TouchUpdate:
    case QEvent::TouchEnd:
    case QEvent::TabletPress:
    case QEvent::TabletRelease:
        return true;
    case QEvent::DragEnter:
    case QEvent::DragMove:
    case QEvent::Drop: {
        auto *drop = static_cast<QDropEvent *>(event);
        const auto files = drop->mimeData()->urls();
        drop->setAccepted(files.size() == 1);
        if (event->type() == QEvent::Drop && files.size() == 1) emit dropped(files.first());
        return true;
    }
    default: return false;
    }
}
