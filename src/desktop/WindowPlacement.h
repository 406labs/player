#pragma once

#include <QRect>
#include <QString>
#include <optional>

class QWindow;

// Keep the last normal placement in memory while the same QWindow is used
// for fullscreen, PiP and the mini player. Only write settings on quit.
class WindowPlacement {
public:
    static std::optional<QPoint> restore(QWindow &window, bool wayland);
    void remember(const QWindow &window, bool compact);
    void save(bool wayland) const;

private:
    QSize size;
    QPoint framePosition;
    QSize decorations;
    QString screen;
    QRect area;
};
