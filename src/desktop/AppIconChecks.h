#pragma once
#include "AppIcon.h"
#include <QColor>
#include <QDebug>
#include <QRect>

namespace AppIconChecks {
inline bool alike(QRgb pixel, QRgb other, int slack) {
    return qAbs(qAlpha(pixel) - qAlpha(other)) <= slack && qAbs(qRed(pixel) - qRed(other)) <= slack
        && qAbs(qGreen(pixel) - qGreen(other)) <= slack && qAbs(qBlue(pixel) - qBlue(other)) <= slack;
}

// What the badge of a build made from source has to hold at one size. It only covers plain,
// opaque tile: the icon keeps its outline, which macOS needs to show it at full size, and its
// play triangle. It is a mark in the bottom right corner from 16 px, and from 32 px a readable
// "<>": rows through it cross accent, stroke, accent, stroke, accent.
// An icon read back from an ICNS file needs some slack for its colors.
inline bool badged(const QImage &clean, const QImage &dev, QColor background, QColor accent, int slack = 0) {
    const int size = clean.width();
    if (clean.isNull() || dev.size() != clean.size()) return false;
    QRect box;
    for (int y = 0; y < size; ++y) for (int x = 0; x < size; ++x) {
        if (clean.pixel(x, y) == dev.pixel(x, y)) continue;
        box |= QRect(x, y, 1, 1);
        if (!alike(clean.pixel(x, y), background.rgba(), slack) || qAlpha(dev.pixel(x, y)) < 255 - slack) {
            qWarning() << "The badge changed more than plain tile at" << x << y << "of" << size;
            return false;
        }
    }
    int marked = 0, rows = 0;
    for (int y = box.top(); y <= box.bottom(); ++y) {
        int strokes = 0;
        bool inside = false, stroke = false;
        for (int x = box.left(); x <= box.right(); ++x) {
            const QRgb pixel = dev.pixel(x, y);
            // A stroke lies between two runs of accent, unlike the tile around the badge.
            if (alike(pixel, accent.rgba(), 48)) { ++marked; strokes += stroke; inside = true; stroke = false; }
            else if (inside && alike(pixel, background.rgba(), 48)) stroke = true;
        }
        if (strokes == 2) ++rows;
    }
    if (box.left() >= size / 2 && box.top() >= size / 2 && marked >= 8 && (size < 32 || rows >= qMax(3, box.height() / 3))) return true;
    qWarning() << "No readable badge at" << size << box << marked << rows;
    return false;
}

// Every size from Finder's and the taskbar's smallest up, for both icon grids.
inline bool badges() {
    const QList<QPair<QColor, QColor>> themes{{Qt::black, Qt::white}, {QColor("#0f0f11"), QColor("red")}, {Qt::white, Qt::black}};
    for (const auto &[background, accent] : themes) for (double inset : {AppIcon::macPadding, AppIcon::windowsPadding})
        for (int size = 16; size <= 1024; size += size < 64 ? 1 : size) {
            const auto clean = AppIcon::render(background, accent, size, inset);
            if (!badged(clean, AppIcon::devBadge(clean, background, accent, inset), background, accent)) {
                qWarning() << "Badge failed for" << background.name() << accent.name() << "with padding" << inset;
                return false;
            }
        }
    return true;
}
}
