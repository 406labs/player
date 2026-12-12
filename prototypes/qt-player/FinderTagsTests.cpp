#include "FinderTags.h"
#include <QTemporaryDir>
#include <QFile>
#include <sys/xattr.h>

int main() {
    QTemporaryDir dir;
    if (!dir.isValid()) return 1;
    auto a = dir.filePath("First.mkv"), b = dir.filePath("Second.mkv");
    for (auto path : {a,b}) if (!QFile(path).open(QIODevice::WriteOnly)) return 2;
    QStringList tags;
    if (!FinderTags::write(a, {"Keep\n3", "last-seen\n4"}) ||
        !FinderTags::write(b, {"Other", "Blue\n4"}) ||
        !FinderTags::mark(b, 6)) return 3;
    if (!FinderTags::read(a, tags) || tags != QStringList{"Keep\n3"}) return 4;
    if (!FinderTags::read(b, tags) || tags != QStringList{"Other", "Blue\n4", "last-seen\n6"}) return 5;
    if (!FinderTags::mark(b, 0) || !FinderTags::read(b, tags) || tags.last() != "last-seen") return 6;
    if (setxattr(QFile::encodeName(a), "com.apple.metadata:_kMDItemUserTags", "broken", 6, 0, 0)) return 7;
    if (FinderTags::mark(a, 2) || FinderTags::read(a, tags) ||
        !FinderTags::read(b, tags) || tags.last() != "last-seen") return 8;
    return 0;
}
