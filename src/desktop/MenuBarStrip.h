#pragma once
#include <QList>
#include <QObject>
#include <QPointer>
#include <memory>

class QMenu;
class QQuickItem;
class QQuickWindow;

// The menu bar at the top of the window on Linux and Windows. MenuStrip.qml draws the
// titles; each opens one of the same QMenus that macOS shows in its global menu bar.
class MenuBarStrip final : public QObject {
    Q_OBJECT
public:
    // root is the player item: canOpenMenu gates the keyboard, and menuBarOpen
    // tells it that a menu has the keys.
    MenuBarStrip(QQuickWindow &window, QQuickItem &root, const QList<QMenu *> &menus);
    ~MenuBarStrip() override;
    QQuickItem *item() const { return strip.get(); }
    // Opens a menu under its title. From the keyboard, the first command is selected.
    Q_INVOKABLE void open(int index, bool keyboard);
    // The object that had the keys before the first menu opened. An open menu takes
    // them, so Edit's commands act on this until the user leaves the bar.
    QObject *editTarget() const { return target; }
protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
private:
    bool menuEvent(QMenu *menu, QEvent *event);
    bool inOpenMenu(QObject *object) const;
    void switchTo(int index, bool keyboard);
    int titleAt(const QPointF &global) const;
    QQuickItem *title(int index) const;

    QQuickWindow &window;
    QQuickItem &root;
    QList<QPointer<QMenu>> menus;
    std::unique_ptr<QQuickItem> strip;
    int current = -1;
    QPointer<QObject> target;
    bool altAlone = false;
};
