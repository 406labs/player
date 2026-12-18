#pragma once
#include <QImage>

namespace AppIcon {
// Empty space on each side of the 1024-point canvas. macOS and Linux keep the Mac icon grid.
// Windows draws app icons almost edge to edge, including in Open with and the taskbar.
inline constexpr double macPadding = 100, windowsPadding = 32;
#ifdef Q_OS_WIN
inline constexpr double padding = windowsPadding;
#else
inline constexpr double padding = macPadding;
#endif
QImage render(const QColor &background, const QColor &accent, int size = 512, double inset = padding);
// The same icon with a "<>" badge inside its bottom right corner, which tells a build made
// from source from the installed Player wherever the icon shows.
QImage devBadge(QImage icon, const QColor &background, const QColor &accent, double inset = padding);
// True in a build made from source, which calls itself Player Dev. Windows and Linux compile
// it in from PLAYER_DEV_BUILD. On macOS the local bundle carries PlayerDevBuild in its
// Info.plist, and Player.app never does.
bool devBuild();
// The icon Player shows for itself while it runs.
inline QImage themed(const QColor &background, const QColor &accent) {
    const auto icon = render(background, accent);
    return devBuild() ? devBadge(icon, background, accent) : icon;
}
#ifdef Q_OS_MACOS
// A null image restores the bundled icon.
void persist(const QImage &icon);
#endif
}
