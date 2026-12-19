#include "WindowPlacement.h"
#include <QGuiApplication>
#include <QScreen>
#include <QSettings>
#include <QWindow>

void WindowPlacement::remember(const QWindow &window, bool compact) {
    if (compact || window.windowState() != Qt::WindowNoState || !window.screen() || window.size().isEmpty()) return;
    size = window.size();
    framePosition = window.framePosition();
    decorations = window.frameGeometry().size() - size;
    screen = window.screen()->name();
    area = window.screen()->availableGeometry();
}

void WindowPlacement::save(bool wayland) const {
    if (size.isEmpty()) return;
    QSettings settings;
    settings.beginGroup("mainWindow");
    settings.setValue("size", size);
    if (wayland) {
        settings.remove("position");
        return;
    }
    settings.setValue("position", framePosition);
    settings.setValue("decorations", decorations);
    settings.setValue("screen", screen);
    settings.setValue("area", area);
}

std::optional<QPoint> WindowPlacement::restore(QWindow &window, bool wayland) {
    QSettings settings;
    settings.beginGroup("mainWindow");
    const auto size = settings.value("size").toSize();
    auto *screen = QGuiApplication::primaryScreen();
    if (size.isEmpty()) {
        const auto area = screen->availableGeometry();
        window.resize(QSize(1120, 740).boundedTo(area.size() - QSize(32, 56)).expandedTo(window.minimumSize()));
#ifdef Q_OS_MACOS
        window.create();
        const auto space = area.size() - window.frameGeometry().size();
        window.setFramePosition(area.topLeft() + QPoint(space.width() / 2, space.height() / 4));
#endif
        return std::nullopt;
    }
    if (wayland) {
        window.resize(size.boundedTo(screen->availableSize()).expandedTo(window.minimumSize()));
        return std::nullopt;
    }

    const auto name = settings.value("screen").toString();
    const auto savedArea = settings.value("area").toRect();
    const auto position = settings.value("position");
    bool matched = false;
    for (auto *candidate : QGuiApplication::screens()) {
        if (candidate->name() == name && candidate->availableGeometry() == savedArea && position.canConvert<QPoint>()) {
            screen = candidate;
            matched = true;
            break;
        }
    }
    window.setScreen(screen);
    window.create();
    const auto area = screen->availableGeometry();
    // X11 may not report the frame margins until the window manager maps it.
    auto decorations = window.frameGeometry().size() - window.size();
    if (decorations.isNull()) decorations = settings.value("decorations").toSize().expandedTo({0, 0});
    const auto content = size.boundedTo(area.size() - decorations).expandedTo(window.minimumSize());
    window.resize(content);
    const auto space = (area.size() - content - decorations).expandedTo({0, 0});
    const auto offset = matched ? position.toPoint() - area.topLeft() : QPoint(space.width() / 2, space.height() / 4);
    const auto frame = area.topLeft() + QPoint(qBound(0, offset.x(), space.width()),
                                              qBound(0, offset.y(), space.height()));
    window.setFramePosition(frame);
    return frame;
}
