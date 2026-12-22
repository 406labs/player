#include "FinderTags.h"
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <cerrno>
#include <sys/stat.h>
#include <sys/xattr.h>

// The freedesktop attributes that Dolphin and Baloo show.
namespace FinderTags {
static constexpr char attribute[] = "user.xdg.tags";
static constexpr char commentAttribute[] = "user.xdg.comment";
static constexpr char tag[] = "last-seen";

// A filesystem without user attributes has nowhere to show a tag, so it isn't a failure.
// EPERM is a real failure: an immutable or append-only file never got the tag, so mark() must not move it.
static bool unsupported() { return errno == ENOTSUP; }

static bool get(const QByteArray &name, const char *key, QByteArray &value) {
    value.clear();
    auto n = lgetxattr(name, key, nullptr, 0);
    if (n < 0) return errno == ENODATA || unsupported();
    value.resize(n);
    n = lgetxattr(name, key, value.data(), n);
    if (n < 0) return false;
    value.truncate(n);
    return true;
}

static bool set(const QByteArray &name, const char *key, const QByteArray &value) {
    if (value.isEmpty()) return !lremovexattr(name, key) || errno == ENODATA || unsupported();
    return !lsetxattr(name, key, value.constData(), value.size(), 0) || unsupported();
}

bool read(const QString &path, QStringList &tags) {
    QByteArray value;
    const bool ok = get(QFile::encodeName(path), attribute, value);
    tags = QString::fromUtf8(value).split(',', Qt::SkipEmptyParts);
    return ok;
}

bool write(const QString &path, const QStringList &tags) {
    return set(QFile::encodeName(path), attribute, tags.join(',').toUtf8());
}

static bool update(const QString &path, bool seen) {
    QStringList tags;
    if (!read(path, tags)) return false;
    auto next = tags;
    next.removeAll(tag);
    if (seen) next.append(tag);
    return next == tags || write(path, next);
}

// Freedesktop tags have no color, so the Finder color is ignored.
bool mark(const QString &path, int, bool *tagged) {
    if (tagged) *tagged = false;
    struct stat file{};
    if (lstat(QFile::encodeName(path), &file) || !S_ISREG(file.st_mode)) return false;
    if (!update(path, true)) return false;
    if (tagged) *tagged = true;
    bool ok = true;
    for (const auto &item : QFileInfo(path).dir().entryInfoList(QDir::Files | QDir::Hidden | QDir::NoSymLinks)) {
        struct stat other{};
        if (lstat(QFile::encodeName(item.filePath()), &other) || !S_ISREG(other.st_mode)) continue;
        if (other.st_ino == file.st_ino && other.st_dev == file.st_dev) continue;
        if (!update(item.filePath(), false)) ok = false;
    }
    return ok;
}

// Player writes one percentage on the first line. Older versions also wrote a line such as
// "last-seen: 20% (1 / 5)", so only that exact form counts as theirs.
static bool legacyLine(const QString &line) {
    static const QRegularExpression legacy("^last-seen: [0-9]{1,3}% \\([0-9]+ / [0-9]+\\)$");
    return legacy.match(line).hasMatch();
}

// The percentage goes on the first line. Only Player's own header is replaced, so
// everything else stays as written, blank lines and lines that look like progress included.
bool comment(const QString &path, int percent) {
    const auto name = QFile::encodeName(path);
    QByteArray value;
    if (!get(name, commentAttribute, value)) return false;
    QStringList lines;
    if (!value.isEmpty()) lines = QString::fromUtf8(value).split('\n');
    static const QRegularExpression current("^[0-9]{1,3}%$");
    qsizetype header = !lines.isEmpty() && current.match(lines.first()).hasMatch() ? 1 : 0;
    while (header < lines.size() && legacyLine(lines[header])) ++header;
    lines.remove(0, header);
    lines.prepend(QString("%1%").arg(percent));
    return set(name, commentAttribute, lines.join('\n').toUtf8());
}
}
