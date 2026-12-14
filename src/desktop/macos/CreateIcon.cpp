#include "../AppIcon.h"
#include <QDir>

int main(int argc, char **argv) {
    if (argc != 2) return 1;
    const QDir output(QString::fromUtf8(argv[1]));
    if (!output.mkpath(".")) return 1;
    for (int size : {16, 32, 128, 256, 512}) {
        for (int scale : {1, 2}) {
            const auto name = QString("icon_%1x%1%2.png").arg(size).arg(scale == 2 ? "@2x" : "");
            if (!AppIcon::render(Qt::black, Qt::white, size * scale).save(output.filePath(name))) return 1;
        }
    }
}
