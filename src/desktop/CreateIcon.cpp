#include "AppIcon.h"
#include <QBuffer>
#include <QCoreApplication>
#include <QDataStream>
#include <QDir>
#include <QFile>

namespace {
// Windows picks the closest size for each place it shows the icon. Draw every
// common size from the vector artwork instead of letting it shrink one image.
bool writeIco(const QString &path) {
    const QList<int> sizes{16, 20, 24, 32, 40, 48, 64, 256};
    QList<QByteArray> images;
    for (int size : sizes) {
        QByteArray png;
        QBuffer buffer(&png);
        if (!buffer.open(QIODevice::WriteOnly)
            || !AppIcon::render(Qt::black, Qt::white, size, AppIcon::windowsPadding).save(&buffer, "PNG"))
            return false;
        images << png;
    }
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return false;
    QDataStream out(&file);
    out.setByteOrder(QDataStream::LittleEndian);
    out << quint16(0) << quint16(1) << quint16(sizes.size());
    quint32 offset = 6 + 16 * sizes.size();
    for (qsizetype i = 0; i < sizes.size(); ++i) {
        const auto side = quint8(sizes[i] >= 256 ? 0 : sizes[i]);
        out << side << side << quint8(0) << quint8(0) << quint16(1) << quint16(32)
            << quint32(images[i].size()) << offset;
        offset += images[i].size();
    }
    for (const auto &png : images) out.writeRawData(png.constData(), png.size());
    return out.status() == QDataStream::Ok && file.flush();
}
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    if (argc != 2) return 1;
    const QString path = app.arguments().at(1);
    if (path.endsWith(".ico")) return writeIco(path) ? 0 : 1;
    if (path.endsWith(".png")) return AppIcon::render(Qt::black, Qt::white, 512).save(path) ? 0 : 1;
    const QDir output(path);
    if (!output.mkpath(".")) return 1;
    for (int size : {16, 32, 128, 256, 512}) {
        for (int scale : {1, 2}) {
            const auto name = QString("icon_%1x%1%2.png").arg(size).arg(scale == 2 ? "@2x" : "");
            if (!AppIcon::render(Qt::black, Qt::white, size * scale, AppIcon::macPadding).save(output.filePath(name))) return 1;
        }
    }
}
