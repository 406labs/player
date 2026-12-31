#include "Startup.h"
#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QDropEvent>
#include <QEventLoop>
#include <QMimeData>
#include <QPainter>
#include <QQuickWindow>
#include <QThread>
#include <QTimer>
#include <QUrl>
#include <atomic>

Startup::Startup(QQuickWindow &window, std::unique_ptr<QQuickItem> cover) : window(window), screen(cover.release()) {
    if (!screen) return;
    screen->setParentItem(window.contentItem());
    connect(screen, SIGNAL(finished()), screen, SLOT(deleteLater()));
    // This thread stands still while Qt asks what to draw, in whichever thread that is.
    connect(&window, &QQuickWindow::beforeSynchronizing, screen, [screen = screen.data()] {
        const bool threaded = QThread::currentThread() != screen->thread();
        QMetaObject::invokeMethod(screen, [=] { screen->setProperty("threaded", threaded); }, Qt::QueuedConnection);
    }, Qt::ConnectionType(Qt::DirectConnection | Qt::SingleShotConnection));
}

Startup::~Startup() { delete screen; }

bool Startup::open(const std::function<bool()> &wanted, const std::function<void()> &show, const std::function<bool()> &ready) {
    constexpr auto flags = QEventLoop::ExcludeUserInputEvents;
    int pictures = 0;
    bool done = false;
    // Where Qt draws in a thread of its own, the line goes on without this one as soon as that thread knows about it.
    // Elsewhere, the first picture can be lost while the window opens.
    std::atomic_bool moving = false;
    const auto drawn = [&] { return pictures > (moving ? 0 : 1); };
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
        } else if ((showing && drawn()) || ((!showing || patience.hasExpired()) && ready())) {
            done = true;
            loop.quit();
        }
    };
    QCoreApplication::instance()->installEventFilter(this);
    // A file opened from Finder arrives with the first events, before the window shows.
    QCoreApplication::processEvents(flags);
    // This thread stands still meanwhile.
    connect(&window, &QQuickWindow::afterSynchronizing, &loop, [&] { if (screen && screen->property("threaded").toBool()) moving = true; }, Qt::DirectConnection);
    connect(&window, &QQuickWindow::frameSwapped, &loop, [&] {
        if (++pictures < 2) window.update();
        look();
    });
    QTimer timer;
    connect(&timer, &QTimer::timeout, &loop, look);
    timer.start(2);
    loop.exec(flags);
    QCoreApplication::instance()->removeEventFilter(this);
    if (!window.isVisible()) delete screen;
    // Someone who quit before this, such as at a question, ends the loop at once.
    return done && !leaving;
}

void Startup::handOver(QQuickItem *history) {
    if (!history) delete screen;
    if (screen) {
        screen->setParentItem(history);
        screen->setProperty("home", QVariant::fromValue(history));
    }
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

QImage StartMark::requestImage(const QString &color, QSize *size, const QSize &) {
    // Large enough for the logo at its largest on a display that shows each point with several pixels.
    constexpr int side = 132;
    QImage image(side, side, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor('#' + color));
    painter.scale(side / 24., side / 24.);
    // As "play" in HistoryGlyph.qml.
    painter.drawPolygon(QPolygonF{{5, 3}, {21, 12}, {5, 21}});
    if (size) *size = image.size();
    return image;
}
