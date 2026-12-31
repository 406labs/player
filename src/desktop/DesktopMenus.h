#pragma once
#include <QApplication>
#include <QPointer>
#include <QUrl>
#include <functional>
#include <memory>
#include <vector>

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
    // Opens a file in the existing window and brings it forward. An empty URL only raises it.
    // On Wayland, activation is the launching process's token, without which the
    // compositor only marks the window as wanting attention.
    void open(const QUrl &url, const QString &activation = {});
    // Runs as quitting starts, before any window closes.
    std::function<void()> beforeQuit;
protected:
    bool event(QEvent *event) override;
private:
    QUrl pending;
    QPointer<Playback> player;
    QPointer<QQuickWindow> target;
};

class MenuBarStrip;

class DesktopMenus final : public QObject {
public:
    DesktopMenus(QQuickWindow &window, QQuickItem &root, Playback &player);
    ~DesktopMenus() override;
    // The menu bar drawn above the player on Linux and Windows; null on macOS.
    QQuickItem *strip() const;
private:
    // macOS shows the menus in its global menu bar. Elsewhere they belong to these
    // menus and open from the window's own bar.
    std::unique_ptr<QMenuBar> native;
    std::vector<std::unique_ptr<QMenu>> menus;
    std::unique_ptr<MenuBarStrip> bar;
};
