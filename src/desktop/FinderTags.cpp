#include "FinderTags.h"
#include <QFileInfo>
#include <QDir>
#include <CoreFoundation/CoreFoundation.h>
#include <sys/xattr.h>
#include <sys/stat.h>

namespace FinderTags {
static constexpr char attribute[] = "com.apple.metadata:_kMDItemUserTags";

bool read(const QString &path, QStringList &tags) {
    tags.clear();
    const auto name = QFile::encodeName(path);
    auto n = getxattr(name, attribute, nullptr, 0, 0, XATTR_NOFOLLOW);
    if (n < 0) return errno == ENOATTR;
    if (!n) return true;
    QByteArray bytes(n, Qt::Uninitialized);
    if (getxattr(name, attribute, bytes.data(), n, 0, XATTR_NOFOLLOW) != n) return false;
    auto data = bytes.toCFData();
    auto list = CFPropertyListCreateWithData(nullptr, data, kCFPropertyListImmutable, nullptr, nullptr);
    CFRelease(data);
    if (!list) return false;
    bool valid = CFGetTypeID(list) == CFArrayGetTypeID();
    if (valid) {
        auto array = static_cast<CFArrayRef>(list);
        for (CFIndex i = 0; i < CFArrayGetCount(array); ++i) {
            auto value = CFArrayGetValueAtIndex(array, i);
            if (CFGetTypeID(value) != CFStringGetTypeID()) { valid = false; break; }
            tags.append(QString::fromCFString(static_cast<CFStringRef>(value)));
        }
    }
    CFRelease(list);
    return valid;
}

bool write(const QString &path, const QStringList &tags) {
    auto array = CFArrayCreateMutable(nullptr, 0, &kCFTypeArrayCallBacks);
    for (const auto &tag : tags) {
        auto text = tag.toCFString();
        CFArrayAppendValue(array, text);
        CFRelease(text);
    }
    auto data = CFPropertyListCreateData(nullptr, array, kCFPropertyListBinaryFormat_v1_0, 0, nullptr);
    CFRelease(array);
    if (!data) return false;
    bool ok = !setxattr(QFile::encodeName(path), attribute, CFDataGetBytePtr(data),
                        CFDataGetLength(data), 0, XATTR_NOFOLLOW);
    CFRelease(data);
    return ok;
}

static bool update(const QString &path, int color) {
    QStringList tags;
    if (!read(path, tags)) return false; // Never overwrite an unreadable plist.
    QStringList next;
    for (const auto &tag : tags)
        if (tag.section('\n', 0, 0) != "last-seen") next.append(tag);
    if (color >= 0) next.append(color == 0 ? "last-seen" : QString("last-seen\n%1").arg(color));
    if (next == tags) return true;
    // Clear Finder's legacy label bits only when no preserved tag uses that color.
    const auto name = QFile::encodeName(path);
    unsigned char info[32]{};
    auto size = getxattr(name, "com.apple.FinderInfo", info, sizeof(info), 0, XATTR_NOFOLLOW);
    if (size < 0 && errno != ENOATTR) return false;
    int old = (info[9] & 14) >> 1;
    QString suffix = QString("\n%1").arg(old);
    if (size == 32 && old && tags.contains("last-seen" + suffix) &&
        std::none_of(next.cbegin(), next.cend(), [&](const QString &tag) { return tag.endsWith(suffix); })) {
        info[9] &= ~14;
        if (setxattr(name, "com.apple.FinderInfo", info, sizeof(info), 0, XATTR_NOFOLLOW)) return false;
    }
    return write(path, next);
}

bool mark(const QString &path, int color, bool *tagged) {
    if (tagged) *tagged = false;
    struct stat file{};
    if (color < 0 || color > 7 || lstat(QFile::encodeName(path), &file) || !S_ISREG(file.st_mode)) return false;
    if (!update(path, color)) return false;
    if (tagged) *tagged = true;
    bool ok = true;
    for (const auto &item : QFileInfo(path).dir().entryInfoList(QDir::Files | QDir::Hidden | QDir::NoSymLinks)) {
        struct stat other{};
        if (lstat(QFile::encodeName(item.filePath()), &other) || !S_ISREG(other.st_mode)) continue;
        if (other.st_ino == file.st_ino && other.st_dev == file.st_dev) continue;
        if (!update(item.filePath(), -1)) ok = false;
    }
    return ok;
}
}
