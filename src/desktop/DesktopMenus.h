#pragma once
#include <QApplication>
#include <QPointer>
#include <QUrl>
#include <memory>

class Playback;
class QQuickItem;
class QQuickWindow;
class QMenu;
class QMenuBar;

// Finder can deliver the initial open event before the player is constructed.
class PlayerApplication final : public QApplication {
public:
    using QApplication::QApplication;
    void attach(Playback &playback, QQuickWindow &window);
protected:
    bool event(QEvent *event) override;
private:
    QUrl pending;
    void open(const QUrl &url);
    QPointer<Playback> player;
    QPointer<QQuickWindow> target;
};

class DesktopMenus final : public QObject {
public:
    DesktopMenus(QQuickWindow &window, QQuickItem &root, Playback &player);
    ~DesktopMenus() override;
private:
    std::unique_ptr<QMenuBar> bar;
    std::unique_ptr<QMenu> popup;
};
