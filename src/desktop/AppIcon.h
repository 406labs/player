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
#ifdef Q_OS_MACOS
// A null image restores the bundled Mono icon.
void persist(const QImage &icon);
#endif
}
