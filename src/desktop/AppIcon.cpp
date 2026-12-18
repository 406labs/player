#include "AppIcon.h"
#include <QColorSpace>
#include <cmath>
#include <QPainter>
#include <QPainterPath>

namespace {
// Draw in the 1024-point artwork's coordinates, with y pointing up.
void place(QPainter &paint, int size, double inset) {
    paint.setRenderHint(QPainter::Antialiasing);
    // Center the 940-point artwork, leaving inset points of a 1024-point canvas on each side.
    // Round the margin to whole pixels so small icons keep sharp edges.
    const double margin = std::round(size * inset / 1024.);
    paint.translate(size / 2., size / 2.);
    const double scale = (size - 2 * margin) / 940.;
    paint.scale(scale, -scale);
    paint.translate(-512, -512);
}
}

#ifndef Q_OS_MACOS
bool AppIcon::devBuild() { return PLAYER_DEV_BUILD; }
#endif

QImage AppIcon::render(const QColor &background, const QColor &accent, int size, double inset) {
    QImage icon(size, size, QImage::Format_ARGB32_Premultiplied);
    icon.setColorSpace(QColorSpace::SRgb);
    icon.fill(Qt::transparent);
    QPainter paint(&icon);
    place(paint, size, inset);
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

QImage AppIcon::devBadge(QImage icon, const QColor &background, const QColor &accent, double inset) {
    const int size = icon.width();
    QPainter paint(&icon);
    place(paint, size, inset);
    const QRectF tile = paint.transform().mapRect(QRectF(42, 42, 940, 940));
    // In the tile's bottom right corner, clear of its rounded edge and of the play triangle.
    QRectF badge = paint.transform().mapRect(QRectF(578, 106, 340, 240));
    paint.resetTransform();
    QRect pixels;
    double arm = badge.height() * .29, gap = badge.height() * .2, stroke = badge.height() * .17;
    if (size < 64) {
        // Small sizes blur those proportions into a smudge. Use whole pixels: the largest badge
        // that only covers plain tile, of an odd height so the chevron tips get a row of their own.
        const auto plain = [&](const QRect &area) {
            if (!icon.rect().contains(area)) return false;
            for (int y = area.top(); y <= area.bottom(); ++y) for (int x = area.left(); x <= area.right(); ++x)
                if (icon.pixel(x, y) != background.rgba()) return false;
            return true;
        };
        const QPoint corner = tile.bottomRight().toPoint();
        QRect fit;
        for (int height = 2 * qRound((badge.height() - 1) / 2) + 1; fit.isNull() && height >= 3; height -= 2) {
            // From 5 px up there are chevrons, which need this width and a clear pixel towards the triangle.
            const int widest = qRound(height * 1.42), apart = height < 5 ? 0 : 1;
            for (int width = widest; fit.isNull() && width >= qMax(widest - 1, height + 2 * apart); --width) {
                for (int edge = 1; fit.isNull() && edge < height; ++edge) {
                    const QRect area(corner.x() - edge - width, corner.y() - edge - height, width, height);
                    if (plain(area.adjusted(-apart, 0, 0, 0)) && plain(area.adjusted(0, -apart, 0, 0))) fit = area;
                }
            }
        }
        if (fit.isNull()) {
            paint.end();
            return icon;
        }
        badge = pixels = fit;
        arm = (fit.height() - 3) / 2.;
        gap = fit.width() / 2. - arm - 1.5;
        stroke = qMax(1.2, fit.height() * .17);
    }
    // macOS shrinks an icon onto a grey plate when its outline differs from the tile's,
    // so the badge never paints where the tile is transparent.
    paint.setCompositionMode(QPainter::CompositionMode_SourceAtop);
    paint.setPen(Qt::NoPen);
    paint.setBrush(accent);
    paint.drawRoundedRect(badge, badge.height() * .36, badge.height() * .36);
    // Vector chevrons stay legible where a font's "<>" would not. Below 5 px there is
    // no room for them, and the badge alone marks the icon.
    QPainterPath chevrons;
    for (int side : {-1, 1}) {
        chevrons.moveTo(badge.center() + QPointF(side * gap, -arm));
        chevrons.lineTo(badge.center() + QPointF(side * (gap + arm), 0));
        chevrons.lineTo(badge.center() + QPointF(side * gap, arm));
    }
    if (pixels.height() == 5) {
        // Five rows are too few for a stroke, which fills in to two bars. Place each pixel:
        // a tip on the middle row and an arm above and below it, one column inwards.
        for (int side : {0, 1}) {
            const int tip = side ? pixels.right() - 1 : pixels.left() + 1, inner = side ? tip - 1 : tip + 1;
            paint.fillRect(tip, pixels.top() + 2, 1, 1, background);
            paint.fillRect(inner, pixels.top() + 1, 1, 1, background);
            paint.fillRect(inner, pixels.top() + 3, 1, 1, background);
        }
        paint.end();
        return icon;
    }
    // Filled as an outline: Qt draws thin pens with a faster rasterizer that blurs one side.
    const QPainterPathStroker pen(QPen(background, stroke, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    if (arm >= 1) paint.fillPath(pen.createStroke(chevrons), background);
    paint.end();
    return icon;
}
