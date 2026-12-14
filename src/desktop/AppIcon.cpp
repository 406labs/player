#include "AppIcon.h"
#include <QColorSpace>
#include <QPainter>
#include <QPainterPath>

QImage AppIcon::render(const QColor &background, const QColor &accent, int size, double inset) {
    QImage icon(size, size, QImage::Format_ARGB32_Premultiplied);
    icon.setColorSpace(QColorSpace::SRgb);
    icon.fill(Qt::transparent);
    QPainter paint(&icon);
    paint.setRenderHint(QPainter::Antialiasing);
    // Center the 940-point artwork on a 1024-point canvas, leaving inset points on each side.
    paint.translate(size / 2., size / 2.);
    const double scale = size / 1024. * (1024. - 2 * inset) / 940.;
    paint.scale(scale, -scale);
    paint.translate(-512, -512);
    paint.setPen(QPen(QColor(255, 255, 255, 31), 3));
    paint.setBrush(background);
    paint.drawRoundedRect(QRectF(42, 42, 940, 940), 215, 215);
    QPainterPath play;
    play.moveTo(410, 300);
    play.lineTo(735, 500);
    play.cubicTo(750, 510, 750, 520, 735, 530);
    play.lineTo(410, 730);
    play.cubicTo(395, 740, 380, 730, 380, 712);
    play.lineTo(380, 318);
    play.cubicTo(380, 300, 395, 290, 410, 300);
    paint.fillPath(play, accent);
    paint.end();
    return icon;
}
