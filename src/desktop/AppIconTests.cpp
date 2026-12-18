#include "AppIconChecks.h"
#include <QBuffer>
#include <QCoreApplication>
#include <QDataStream>
#include <QFile>

namespace {
// Every image in an icon file: one PNG, or the PNGs CreateIcon.cpp puts in an ICO.
QList<QImage> images(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    const auto data = file.readAll();
    if (!path.endsWith(".ico")) return {QImage::fromData(data, "PNG")};
    QDataStream in(data);
    in.setByteOrder(QDataStream::LittleEndian);
    quint16 reserved, type, count;
    in >> reserved >> type >> count;
    QList<QImage> found;
    for (int i = 0; i < count && in.status() == QDataStream::Ok; ++i) {
        quint8 width, height, colors, unused;
        quint16 planes, bits;
        quint32 bytes, offset;
        in >> width >> height >> colors >> unused >> planes >> bits >> bytes >> offset;
        found << QImage::fromData(data.mid(offset, bytes), "PNG");
    }
    return found;
}

// As a PNG file holds it.
QImage stored(const QImage &image) {
    QByteArray png;
    QBuffer buffer(&png);
    return buffer.open(QIODevice::WriteOnly) && image.save(&buffer, "PNG") ? QImage::fromData(png, "PNG") : QImage();
}
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    if (!AppIconChecks::badges()) return 1;
    if (argc != 3) return argc == 1 ? 0 : 2;
    // The icon this build embeds or installs is badged exactly when the build says it is made from source.
    const bool dev = app.arguments().at(1) == "dev";
    const QString path = app.arguments().at(2);
    const bool ico = path.endsWith(".ico");
#ifndef Q_OS_MACOS
    if (AppIcon::devBuild() != dev) {
        qWarning() << "The compiled mode differs from the configured one";
        return 3;
    }
#endif
    const auto found = images(path);
    if (found.size() != (ico ? 8 : 1)) return 4;
    for (const auto &image : found) {
        const double inset = ico ? AppIcon::windowsPadding : AppIcon::padding;
        const auto clean = AppIcon::render(Qt::black, Qt::white, image.width(), inset);
        if (image.isNull() || image != stored(dev ? AppIcon::devBadge(clean, Qt::black, Qt::white, inset) : clean)) {
            qWarning() << path << "holds an unexpected icon at" << image.width();
            return 5;
        }
    }
    return 0;
}
