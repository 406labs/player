#include "AppIcon.h"
#include <QCoreApplication>
#include <QDir>

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    if (argc != 2) return 1;
    const QString path = app.arguments().at(1);
    if (path.endsWith(".ico") || path.endsWith(".png")) {
        const int size = path.endsWith(".ico") ? 128 : 512;
        return AppIcon::render(Qt::black, Qt::white, size).save(path) ? 0 : 1;
    }
    const QDir output(path);
    if (!output.mkpath(".")) return 1;
    for (int size : {16, 32, 128, 256, 512}) {
        for (int scale : {1, 2}) {
            const auto name = QString("icon_%1x%1%2.png").arg(size).arg(scale == 2 ? "@2x" : "");
            if (!AppIcon::render(Qt::black, Qt::white, size * scale).save(output.filePath(name))) return 1;
        }
    }
}
