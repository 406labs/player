#include "FinderTags.h"
#include <QTemporaryDir>
#include <QFile>
#include <cerrno>
#include <cstdio>
#include <sys/xattr.h>

static QByteArray attribute(const QString &path, const char *key) {
    char value[256];
    auto n = getxattr(QFile::encodeName(path), key, value, sizeof(value));
    return n < 0 ? QByteArray("<none>") : QByteArray(value, n);
}

int main() {
    QTemporaryDir dir;
    if (!dir.isValid()) return 1;
    auto a = dir.filePath("First.mkv"), b = dir.filePath("Second.mkv"), c = dir.filePath("Third.mkv");
    for (auto path : {a,b,c}) if (!QFile(path).open(QIODevice::WriteOnly)) return 2;
    // Some filesystems refuse user attributes. Player stays silent there, so the test can't observe anything.
    if (setxattr(QFile::encodeName(c), "user.player-probe", "1", 1, 0)) {
        if (errno != ENOTSUP) return 3;
        std::printf("Skipped: %s has no user extended attributes.\n", qPrintable(dir.path()));
        return 77;
    }
    QStringList tags;
    // Dolphin writes a plain comma-separated list.
    if (setxattr(QFile::encodeName(a), "user.xdg.tags", "Keep,last-seen", 14, 0) ||
        !FinderTags::write(b, {"Other", "Blue"}) || !FinderTags::mark(b, 6)) return 4;
    if (attribute(a, "user.xdg.tags") != "Keep") return 5;
    if (attribute(b, "user.xdg.tags") != "Other,Blue,last-seen") return 6;
    if (attribute(c, "user.xdg.tags") != "<none>") return 7;
    if (!FinderTags::mark(c, 0) || !FinderTags::read(b, tags) || tags != QStringList{"Other", "Blue"}) return 8;
    // Removing the only tag drops the attribute, as Dolphin does.
    if (attribute(c, "user.xdg.tags") != "last-seen" || !FinderTags::mark(a, 0) || attribute(c, "user.xdg.tags") != "<none>") return 9;
    if (!FinderTags::read(a, tags) || tags != QStringList{"Keep", "last-seen"}) return 10;
    if (FinderTags::mark(dir.path(), 0)) return 11;

    // The percentage replaces older progress lines and keeps the user's notes.
    if (!FinderTags::comment(a, 12) || attribute(a, "user.xdg.comment") != "12%") return 12;
    const QByteArray notes = "\n40%\nlast-seen: 3\nGreat episode\n\n100% fun";
    if (setxattr(QFile::encodeName(b), "user.xdg.comment", notes.constData(), notes.size(), 0)) return 13;
    if (!FinderTags::comment(b, 57) || attribute(b, "user.xdg.comment") != "57%\nGreat episode\n\n100% fun") return 14;
    if (!FinderTags::comment(b, 100) || attribute(b, "user.xdg.comment") != "100%\nGreat episode\n\n100% fun") return 15;
    return 0;
}
