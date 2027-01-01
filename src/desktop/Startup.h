#pragma once
#include <QObject>
#include <QPointer>
#include <QQuickImageProvider>
#include <QQuickItem>
#include <functional>
#include <memory>

class QQuickWindow;
class QUrl;

// Shows the window before the interface exists, so that a start shows something sooner. The interface is then built in
// one go, without looking at events in between. Nothing can reach it half built, and what someone does meanwhile waits.
class Startup final : public QObject {
    Q_OBJECT
public:
    // The screen, StartScreen.qml, covers the window until History takes its place.
    Startup(QQuickWindow &window, std::unique_ptr<QQuickItem> screen);
    ~Startup() override;
    // Calls show() once wanted() agrees, and returns as soon as the window has drawn. A start that turns out to be for a
    // file never agrees. It returns when ready() does then, and also if the window doesn't draw. Keys and the close
    // button wait for the finished interface. Returns false when someone quits meanwhile.
    bool open(const std::function<bool()> &wanted, const std::function<void()> &show, const std::function<bool()> &ready);
    // The interface is in the window, and the start screen becomes a part of its History. Without History, such as when
    // a file has arrived, it goes at once. Until the interface has been drawn, a click can only have been meant for
    // the start.
    void handOver(QQuickItem *history);
signals:
    // A file was dropped on the window before the interface could take it.
    void dropped(const QUrl &file);
protected:
    bool eventFilter(QObject *object, QEvent *event) override;
private:
    QQuickWindow &window;
    QPointer<QQuickItem> screen;
    bool leaving = false;
};

// The mark in Player's logo, in the color its address names. The interface paints its own a few pictures too late.
class StartMark final : public QQuickImageProvider {
public:
    StartMark() : QQuickImageProvider(Image) {}
    QImage requestImage(const QString &color, QSize *size, const QSize &requested) override;
};
