#include "FinderTags.h"
#include <QTemporaryDir>
#include <QFile>
#include <cerrno>
#include <cstdio>
#include <dlfcn.h>
#include <sys/xattr.h>

// Stands in for libc's lsetxattr, so a write can fail with EPERM as on an immutable
// file, which only root could make.
static QByteArray denied;
extern "C" int lsetxattr(const char *path, const char *name, const void *value, size_t size, int flags) noexcept {
    if (!denied.isEmpty() && denied == path) {
        errno = EPERM;
        return -1;
    }
    using Real = int (*)(const char *, const char *, const void *, size_t, int);
    static const auto real = reinterpret_cast<Real>(dlsym(RTLD_NEXT, "lsetxattr"));
    return real(path, name, value, size, flags);
}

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

    // The percentage replaces Player's header, including an older version's last-seen line, and keeps the user's notes.
    if (!FinderTags::comment(a, 12) || attribute(a, "user.xdg.comment") != "12%") return 12;
    const QByteArray notes = "40%\nlast-seen: 20% (1 / 5)\nGreat episode\n\n100% fun";
    if (setxattr(QFile::encodeName(b), "user.xdg.comment", notes.constData(), notes.size(), 0)) return 13;
    if (!FinderTags::comment(b, 57) || attribute(b, "user.xdg.comment") != "57%\nGreat episode\n\n100% fun") return 14;
    if (!FinderTags::comment(b, 100) || attribute(b, "user.xdg.comment") != "100%\nGreat episode\n\n100% fun") return 15;

    // Notes below the percentage stay as written, even lines that look like progress.
    const QByteArray personal = "Sound mix\n50%\nlast-seen: at the cinema";
    if (setxattr(QFile::encodeName(c), "user.xdg.comment", personal.constData(), personal.size(), 0)) return 16;
    for (int percent : {30, 31, 30})
        if (!FinderTags::comment(c, percent) || attribute(c, "user.xdg.comment") != QString("%1%\n").arg(percent).toUtf8() + personal) return 17;

    // Notes that start the comment, and blank lines after the percentage, are not Player's.
    struct { QByteArray before, after; } kept[] = {
        {"last-seen: at the cinema\nSound mix", "last-seen: at the cinema\nSound mix"},
        {"25%\n\n50%\nlast-seen: at the cinema\nSound mix", "\n50%\nlast-seen: at the cinema\nSound mix"},
    };
    for (const auto &[before, after] : kept) {
        if (setxattr(QFile::encodeName(c), "user.xdg.comment", before.constData(), before.size(), 0)) return 22;
        for (int percent : {30, 31, 30})
            if (!FinderTags::comment(c, percent) || attribute(c, "user.xdg.comment") != QString("%1%\n").arg(percent).toUtf8() + after) return 23;
    }

    // A sibling that can't be updated still leaves the tag on the file, so the view must refresh.
    bool tagged = false;
    if (!FinderTags::mark(a, 0, &tagged) || !tagged) return 24;
    denied = QFile::encodeName(a);
    if (FinderTags::mark(c, 0, &tagged) || !tagged || attribute(c, "user.xdg.tags") != "last-seen") return 25;
    denied.clear();
    if (!FinderTags::mark(a, 0) || attribute(c, "user.xdg.tags") != "<none>") return 26;

    // A file that refuses the tag keeps the folder's last-seen where it was.
    if (!FinderTags::mark(a, 0) || attribute(a, "user.xdg.tags") != "Keep,last-seen") return 18;
    denied = QFile::encodeName(b);
    if (FinderTags::mark(b, 0, &tagged) || tagged) return 19;
    if (attribute(a, "user.xdg.tags") != "Keep,last-seen" || attribute(b, "user.xdg.tags") != "Other,Blue") return 20;
    if (FinderTags::comment(b, 10) || attribute(b, "user.xdg.comment") != "100%\nGreat episode\n\n100% fun") return 21;
    denied.clear();
    return 0;
}
