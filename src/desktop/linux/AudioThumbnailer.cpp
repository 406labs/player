#include "../AudioThumbnail.h"
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const auto args = app.arguments();
    if (args.size() != 4) return 2;
    QFile file(args[1]);
    if (!QFileInfo(file).isFile() || !file.open(QIODevice::ReadOnly) ||
        QFileInfo(file) == QFileInfo(args[2])) return 1;
    auto image = audioThumbnail(file, args[3].toInt());
    QSaveFile output(args[2]);
    return !image.isNull() && output.open(QIODevice::WriteOnly) &&
           image.save(&output, "PNG") && output.commit() ? 0 : 1;
}
