#include "Volumes.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStorageInfo>
#include <QUrl>

#ifdef Q_OS_MACOS
#include <CoreFoundation/CoreFoundation.h>
#endif

namespace {
constexpr auto caseSensitivity =
#ifdef Q_OS_WIN
    Qt::CaseInsensitive;
#else
    Qt::CaseSensitive;
#endif

bool samePath(const QString &a, const QString &b) {
    return QDir::cleanPath(a).compare(QDir::cleanPath(b), caseSensitivity) == 0;
}

// The part of a path below a mount point, or a null string when it is elsewhere.
QString below(const QString &path, const QString &root) {
    const auto base = QDir::cleanPath(root), clean = QDir::cleanPath(path);
    if (clean.compare(base, caseSensitivity) == 0) return QStringLiteral("");
    const auto prefix = base.endsWith('/') ? base : base + '/';
    return clean.startsWith(prefix, caseSensitivity) ? clean.mid(prefix.size()) : QString();
}

#ifdef Q_OS_MACOS
QString resource(CFURLRef url, CFStringRef key) {
    CFTypeRef value = nullptr;
    if (!CFURLCopyResourcePropertyForKey(url, key, &value, nullptr) || !value) return {};
    QString text;
    if (CFGetTypeID(value) == CFStringGetTypeID()) {
        text = "uuid:" + QString::fromCFString(static_cast<CFStringRef>(value));
    } else if (CFGetTypeID(value) == CFURLGetTypeID()) {
        // A share's remount URL names its server and share. Leave out the account.
        QUrl share(QString::fromCFString(CFURLGetString(static_cast<CFURLRef>(value))));
        share.setUserInfo({});
        text = share.toString();
    }
    CFRelease(value);
    return text;
}

QString macVolumeId(const QString &path) {
    const auto bytes = QFile::encodeName(path);
    auto url = CFURLCreateFromFileSystemRepresentation(nullptr, reinterpret_cast<const UInt8 *>(bytes.constData()),
                                                       bytes.size(), QFileInfo(path).isDir());
    if (!url) return {};
    auto id = resource(url, kCFURLVolumeUUIDStringKey);
    if (id.isEmpty()) id = resource(url, kCFURLVolumeURLForRemountingKey);
    CFRelease(url);
    return id;
}
#endif

QString volumeId(const QStorageInfo &info) {
#ifdef Q_OS_MACOS
    return macVolumeId(info.rootPath());
#else
    const auto device = QString::fromLocal8Bit(info.device());
#ifdef Q_OS_WIN
    return device; // \\?\Volume{GUID}\ for local volumes.
#else
    if (!device.startsWith("/dev/")) {
        // //server/share, server:/export and user@host:path name a share. tmpfs and
        // other in-memory file systems have no lasting identity.
        return device.contains('/') || device.contains(':') ? device : QString();
    }
    const auto target = QFileInfo(device).canonicalFilePath();
    const auto links = QDir("/dev/disk/by-uuid").entryInfoList(QDir::AllEntries | QDir::System | QDir::NoDotAndDotDot);
    for (const auto &link : links)
        if (link.canonicalFilePath() == target) return "uuid:" + link.fileName();
    return {};
#endif
#endif
}

QString volumeName(const QStorageInfo &info) {
    if (!info.name().isEmpty()) return info.name();
    const auto root = QDir::cleanPath(info.rootPath());
    static const QRegularExpression drive(R"(^[A-Za-z]:/?$)");
    if (drive.match(root).hasMatch()) return root.left(2);
    const auto name = QDir(root).dirName();
    return name.isEmpty() ? QDir::toNativeSeparators(root) : name;
}

// History saved before Player remembered volumes. Guess the mount point from
// where systems put removable drives and shares.
Volume guessVolume(const QString &folder) {
    // /media/<user>/<drive> on most desktops, /media/<drive> on others.
    const auto user = QRegularExpression::escape(qEnvironmentVariable("USER", "\n"));
    const QRegularExpression patterns[] = {
        QRegularExpression(R"(^([A-Za-z]:)(?=/|$))"),
        QRegularExpression(R"(^//[^/]+/([^/]+))"),
        QRegularExpression(R"(^/Volumes/([^/]+))"),
        QRegularExpression(R"(^/run/media/[^/]+/([^/]+))"),
        QRegularExpression("^/media/" + user + "/([^/]+)"),
        QRegularExpression(R"(^/media/([^/]+))"),
        QRegularExpression(R"(^/mnt/([^/]+))"),
    };
    const auto path = QDir::fromNativeSeparators(folder);
    for (const auto &pattern : patterns) {
        const auto match = pattern.match(path);
        if (!match.hasMatch()) continue;
        const auto root = match.captured(0);
        return {root.size() == 2 ? root + '/' : root, match.captured(1), {}};
    }
    return {};
}
}

QString behindLink(const QString &path) {
    const QFileInfo info(path);
    const auto file = info.isSymbolicLink() ? info.canonicalFilePath() : QString();
    return file.isEmpty() ? path : file;
}

QString listedPath(const QString &path) {
    const QFileInfo info(path);
    if (!info.isSymbolicLink()) return info.canonicalFilePath();
    // Written as Qt lists it. On macOS, others can write the same name differently.
    return QDir(info.dir().canonicalPath()).filePath(QFile::decodeName(QFile::encodeName(info.fileName())));
}

QVariantMap Volume::toMap() const {
    if (isEmpty()) return {};
    QVariantMap map{{"root", root}, {"name", name}};
    if (!id.isEmpty()) map["id"] = id;
    return map;
}

Volume Volume::fromMap(const QVariantMap &map) {
    return {map.value("root").toString(), map.value("name").toString(), map.value("id").toString()};
}

Volume volumeOf(const QString &path) {
    const QStorageInfo info(path);
    if (!info.isValid() || !info.isReady()) return {};
    return {info.rootPath(), volumeName(info), volumeId(info)};
}

QList<Volume> mountedVolumes() {
    QList<Volume> volumes;
    for (const auto &info : QStorageInfo::mountedVolumes())
        if (info.isValid() && info.isReady()) volumes.append({info.rootPath(), volumeName(info), volumeId(info)});
    return volumes;
}

QString mountSignature() {
    QStringList mounts;
    for (const auto &info : QStorageInfo::mountedVolumes())
        // A mapped share keeps its drive letter while offline. Only its readiness changes.
        mounts << info.rootPath() + '\n' + QString::fromLocal8Bit(info.device()) + (info.isReady() ? "" : " offline");
    mounts.sort();
    return mounts.join('\n');
}

QString stableVolumeId(const QString &path) {
#ifdef Q_OS_MACOS
    return macVolumeId(path);
#else
    const QStorageInfo info(path);
    return info.isValid() ? volumeId(info) : QString();
#endif
}

bool onVolume(const QString &folder, const Volume &recorded, const Volume &current) {
    return recorded.isEmpty() || current.isEmpty() || below(folder, recorded.root).isNull()
        || samePath(current.root, recorded.root);
}

Whereabouts whereabouts(const QString &folder, const Volume &recorded, const QList<Volume> &mounted, bool stale) {
    if (!stale && QFileInfo(folder).isDir()) return {Whereabouts::Present, folder, {}};
    const auto volume = recorded.isEmpty() ? guessVolume(folder) : recorded;
    if (volume.isEmpty()) return {Whereabouts::Missing, folder, {}};
    if (!volume.id.isEmpty()) {
        for (const auto &candidate : mounted) {
            if (candidate.id != volume.id) continue;
            // The same drive, mounted elsewhere: another drive letter, or "Series 1"
            // beside a stale "Series".
            const auto relative = below(folder, volume.root);
            if (!samePath(candidate.root, volume.root) && !relative.isNull()) {
                const auto moved = QDir::cleanPath(QDir(candidate.root).filePath(relative));
                if (QFileInfo(moved).isDir()) return {Whereabouts::Present, moved, {}};
            }
            return {Whereabouts::Missing, folder, candidate.name};
        }
        // Another drive may have taken its mount point or drive letter.
        return {Whereabouts::Disconnected, folder, volume.name};
    }
    for (const auto &candidate : mounted)
        if (samePath(candidate.root, volume.root)) return {Whereabouts::Missing, folder, candidate.name};
    return {Whereabouts::Disconnected, folder, volume.name};
}
