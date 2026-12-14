#pragma once
#include <QImage>

namespace AppIcon {
QImage render(const QColor &background, const QColor &accent, int size = 512);
#ifdef Q_OS_MACOS
// A null image restores the bundled Mono icon.
void persist(const QImage &icon);
#endif
}
