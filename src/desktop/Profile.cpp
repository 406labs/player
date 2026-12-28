#include "Profile.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QUrl>
#include <algorithm>
#include <memory>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#else
#include <unistd.h>
#endif

namespace Profile {
namespace {
// macOS keeps the original app's preferences in com.406labs.player.plist, and a native
// com.406labs.Player.plist would be the same file on a disk that ignores case. Player
// keeps an INI file under ~/Library/Preferences/406labs instead.
#ifdef Q_OS_MACOS
constexpr auto ownFormat = QSettings::IniFormat;
#else
constexpr auto ownFormat = QSettings::NativeFormat;
#endif

Identity active = release();

// The profile's own bookkeeping. Settled: it took over from the legacy profile, which is
// never moved into it again. Moving: folders are still on their way. Copied: Player Dev
// has its first copy.
const QString bookkeeping = QStringLiteral("profile/");
const QString settledKey = QStringLiteral("profile/settled");
const QString movingKey = QStringLiteral("profile/moving");
const QString copiedKey = QStringLiteral("profile/copied");

// On Windows, Player's default app registration and the installer's Start menu marker live
// in the same registry key as its settings, and the installer writes them before Player
// first runs. They aren't settings: they never move or copy, and they survive a copy.
bool installerOwned(const QString &key) {
    return key.startsWith(QStringLiteral("Capabilities/")) || key == QStringLiteral("StartMenu");
}

QStringList keys(QSettings &settings) {
    auto all = settings.allKeys();
    all.removeIf([](const QString &key) { return installerOwned(key) || key.startsWith(bookkeeping); });
    return all;
}

using Moves = QList<QPair<QString, QString>>;

// The folders each profile owns. Windows keeps roaming and local data apart, and its cache
// sits inside local data.
const QList<QStandardPaths::StandardLocation> folders{
    QStandardPaths::AppDataLocation, QStandardPaths::AppLocalDataLocation, QStandardPaths::CacheLocation};

Moves folderMoves(const Identity &from, const Identity &to) {
    Moves moves;
    for (const auto type : folders) {
        const auto old = location(from, type), now = location(to, type);
        if (old.isEmpty() || now.isEmpty() || old == now) continue;
        bool seen = false;
        for (const auto &move : moves) seen = seen || move.first == old;
        if (!seen) moves.append({old, now});
    }
    return moves;
}

// macOS and Windows disks usually ignore case, so a saved path may differ from the
// folder's own spelling in case alone.
#if defined(Q_OS_MACOS) || defined(Q_OS_WIN)
constexpr bool ignoreCase = true;
#else
constexpr bool ignoreCase = false;
#endif

// A path with its symlinks resolved, also for a folder that has moved away or doesn't exist
// yet: generated and opened subtitles are saved by canonical path, which differs when part
// of the home folder is a symlink, as on Fedora Atomic.
QString canonical(const QString &path) {
    QString existing = path, rest;
    while (!QFileInfo::exists(existing)) {
        const QFileInfo info(existing);
        const auto parent = info.absolutePath();
        if (parent == existing || parent.isEmpty()) return {};
        rest.prepend("/" + info.fileName());
        existing = parent;
    }
    auto resolved = QFileInfo(existing).canonicalFilePath();
    if (resolved.endsWith('/')) resolved.chop(1);
    return resolved.isEmpty() ? QString() : resolved + rest;
}

struct Spelling {
    QRegularExpression old;
    QString now;
};

// Saved paths and file URLs, in every spelling a record might hold. Each matches a whole
// folder, so a sibling such as PlayerQt-backup stays as it is.
QList<Spelling> spellings(const Moves &moves) {
    Moves all;
    const auto add = [&all](const QString &old, const QString &now) {
        all.append({old, now});
        all.append({QDir::toNativeSeparators(old), QDir::toNativeSeparators(now)});
        all.append({QUrl::fromLocalFile(old).toString(), QUrl::fromLocalFile(now).toString()});
        all.append({QString::fromUtf8(QUrl::fromLocalFile(old).toEncoded()),
                    QString::fromUtf8(QUrl::fromLocalFile(now).toEncoded())});
    };
    for (const auto &[old, now] : moves) {
        add(old, now);
        const auto realOld = canonical(old), realNow = canonical(now);
        if (!realOld.isEmpty() && !realNow.isEmpty() && realOld != old) add(realOld, realNow);
    }
    Moves unique;
    for (const auto &move : all) if (!unique.contains(move)) unique.append(move);
    // Longest first, so a shorter spelling never splits a longer one.
    std::sort(unique.begin(), unique.end(), [](const auto &a, const auto &b) { return a.first.size() > b.first.size(); });
    QList<Spelling> result;
    for (const auto &[old, now] : unique) {
        QRegularExpression pattern(QRegularExpression::escape(old) + QStringLiteral(R"((?=[/\\"']|$))"),
                                   ignoreCase ? QRegularExpression::CaseInsensitiveOption : QRegularExpression::NoPatternOption);
        result.append({pattern, now});
    }
    return result;
}

QString replaced(const QString &text, const QList<Spelling> &spellings) {
    auto result = text;
    for (const auto &spelling : spellings) {
        QString next;
        qsizetype from = 0;
        auto matches = spelling.old.globalMatch(result);
        if (!matches.hasNext()) continue;
        while (matches.hasNext()) {
            const auto match = matches.next();
            next += QStringView(result).mid(from, match.capturedStart() - from);
            next += spelling.now;
            from = match.capturedEnd();
        }
        next += QStringView(result).mid(from);
        result = next;
    }
    return result;
}

QVariant rewrite(const QVariant &value, const QList<Spelling> &spellings) {
    switch (value.typeId()) {
    case QMetaType::QString:
        return replaced(value.toString(), spellings);
    case QMetaType::QByteArray: {
        // Playback records are JSON kept as bytes. Other bytes are left as they are.
        const auto bytes = value.toByteArray();
        const auto text = QString::fromUtf8(bytes);
        return text.toUtf8() == bytes ? QVariant(replaced(text, spellings).toUtf8()) : QVariant(bytes);
    }
    case QMetaType::QStringList: {
        auto list = value.toStringList();
        for (auto &text : list) text = replaced(text, spellings);
        return list;
    }
    case QMetaType::QVariantList: {
        auto list = value.toList();
        for (auto &item : list) item = rewrite(item, spellings);
        return list;
    }
    case QMetaType::QVariantMap: {
        auto map = value.toMap();
        for (auto &item : map) item = rewrite(item, spellings);
        return map;
    }
    default:
        return value;
    }
}

bool makeParent(const QString &path) { return QDir().mkpath(QFileInfo(path).absolutePath()); }

// Moves a file. When one is already there, the old one goes only if nothing is lost: the
// two are the same size, or the old one replaces a shorter copy that an interrupted move
// left behind. Anything else stays where it is.
bool moveFile(const QString &from, const QString &to) {
    const QFileInfo source(from), target(to);
    if (!target.exists() && !target.isSymLink()) return makeParent(to) && QFile::rename(from, to);
    if (source.isSymLink() || !source.isFile() || !target.isFile() || target.isSymLink()) return true;
    if (source.size() == target.size()) return QFile::remove(from);
    if (target.size() < source.size()) return QFile::remove(to) && QFile::rename(from, to);
    return true;
}

// Moves a folder, merging it into one already there.
bool moveFolder(const QString &from, const QString &to) {
    const QFileInfo source(from);
    // A profile folder someone replaced with a link, say to another disk, moves as the link.
    if (source.isSymLink()) return moveFile(from, to);
    if (!source.isDir()) return true;
    if (!QFileInfo::exists(to) && !QFileInfo(to).isSymLink() && makeParent(to) && QDir().rename(from, to)) return true;
    if (!QDir().mkpath(to)) return false;
    bool moved = true;
    const auto entries = QDir(from).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
    for (const auto &entry : entries) {
        const auto target = to + "/" + entry.fileName();
        moved = (entry.isDir() && !entry.isSymLink() ? moveFolder(entry.filePath(), target)
                                                     : moveFile(entry.filePath(), target)) && moved;
    }
    // Files kept because of a conflict leave the folder in place.
    QDir().rmdir(from);
    return moved;
}

// Files this large are hard links in a copy: models, mostly.
constexpr qint64 linkFrom = 16 * 1024 * 1024;

bool hardLink(const QString &from, const QString &to) {
#ifdef Q_OS_WIN
    return CreateHardLinkW(reinterpret_cast<const wchar_t *>(QDir::toNativeSeparators(to).utf16()),
                           reinterpret_cast<const wchar_t *>(QDir::toNativeSeparators(from).utf16()), nullptr);
#else
    return ::link(QFile::encodeName(from).constData(), QFile::encodeName(to).constData()) == 0;
#endif
}

// Copies a folder into another, keeping what's already there. A large file that can't be
// linked is left out: a model downloads again, and nothing else is that large.
bool copyFolder(const QString &from, const QString &to) {
    const QFileInfo source(from);
    if (!source.isDir()) return true;
    if (!QDir().mkpath(to)) return false;
    bool copied = true;
    const auto entries = QDir(from).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
    for (const auto &entry : entries) {
        const auto target = to + "/" + entry.fileName();
        // Qt rebuilds its compiled QML for each copy.
        if (entry.fileName() == QStringLiteral("qmlcache")) continue;
        if (QFileInfo::exists(target) || QFileInfo(target).isSymLink()) continue;
        // On Windows QFile::link makes a shortcut, so a link there is left out.
        if (entry.isSymLink()) {
#ifndef Q_OS_WIN
            copied = QFile::link(entry.symLinkTarget(), target) && copied;
#endif
        }
        else if (entry.isDir()) copied = copyFolder(entry.filePath(), target) && copied;
        else if (entry.size() >= linkFrom) hardLink(entry.filePath(), target);
        else copied = QFile::copy(entry.filePath(), target) && copied;
    }
    return copied;
}

// Removes a folder the move emptied, and the organization folder above it once it's empty.
void prune(const QString &folder, const QString &organization) {
    QDir().rmdir(folder);
    const QFileInfo parent(QFileInfo(folder).absolutePath());
    if (parent.fileName() == organization) QDir().rmdir(parent.filePath());
}

// Removes the emptied settings file or registry key of a profile that moved.
void removeSettings(const Identity &identity) {
#ifdef Q_OS_WIN
    if (identity.format == QSettings::NativeFormat) {
        QSettings organization("HKEY_CURRENT_USER\\Software\\" + identity.organization, QSettings::NativeFormat);
        organization.remove(identity.application);
        organization.sync();
        if (organization.allKeys().isEmpty() && organization.childGroups().isEmpty()) {
            QSettings software("HKEY_CURRENT_USER\\Software", QSettings::NativeFormat);
            software.remove(identity.organization);
        }
        return;
    }
#endif
    std::unique_ptr<QSettings> settings(open(identity));
    const auto file = settings->fileName();
    settings.reset();
    if (QFileInfo(file).isFile()) QFile::remove(file);
    prune(QFileInfo(file).absolutePath(), identity.organization);
}

void copyKeys(QSettings &from, QSettings &to, const QList<Spelling> &spellings) {
    for (const auto &key : keys(from)) to.setValue(key, rewrite(from.value(key), spellings));
}
}

Identity release() { return {"406labs", "Player", ownFormat, "com.406labs.player"}; }
Identity dev() { return {"406labs", "Player Dev", ownFormat, "com.406labs.player.dev"}; }
Identity legacy() {
    return {"PlayerPrototype", "PlayerQt", QSettings::NativeFormat, "com.406labs.player.qt-prototype"};
}

void apply(const Identity &identity) {
    active = identity;
    QCoreApplication::setOrganizationName(identity.organization);
    QCoreApplication::setApplicationName(identity.application);
    QSettings::setDefaultFormat(identity.format);
#ifdef Q_OS_MACOS
    if (identity.format == QSettings::IniFormat)
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, QDir::homePath() + "/Library/Preferences");
#endif
}

const Identity &current() { return active; }
bool isDev() { return active.application == dev().application && active.organization == dev().organization; }

QSettings *open(const Identity &identity) {
    auto *settings = new QSettings(identity.format, QSettings::UserScope, identity.organization, identity.application);
    // macOS adds global preferences to every native domain.
    settings->setFallbacksEnabled(false);
    return settings;
}

QString location(const Identity &identity, QStandardPaths::StandardLocation type) {
    const auto organization = QCoreApplication::organizationName(), application = QCoreApplication::applicationName();
    QCoreApplication::setOrganizationName(identity.organization);
    QCoreApplication::setApplicationName(identity.application);
    const auto path = QStandardPaths::writableLocation(type);
    QCoreApplication::setOrganizationName(organization);
    QCoreApplication::setApplicationName(application);
    return path;
}

bool isEmpty(const Identity &identity) {
    std::unique_ptr<QSettings> settings(open(identity));
    return keys(*settings).isEmpty();
}

Moved move(const Identity &from, const Identity &to) {
    std::unique_ptr<QSettings> source(open(from)), target(open(to));
    if (source->status() != QSettings::NoError || target->status() != QSettings::NoError) return Moved::Failed;
    const bool settled = target->value(settledKey).toBool();
    if (settled && !target->value(movingKey).toBool()) return Moved::Done;
    const auto moves = folderMoves(from, to);
    // Taken while the old folders still exist, for their canonical spellings.
    const auto spelled = spellings(moves);
    target->setValue(movingKey, true);
    target->sync();
    if (target->status() != QSettings::NoError) return settled ? Moved::Pending : Moved::Failed;
    bool moved = true;
    // Folders first, so the settings never point to files that haven't arrived.
    for (const auto &[old, now] : moves) {
        moved = moveFolder(old, now) && moved;
        prune(old, from.organization);
    }
    if (!settled) {
        copyKeys(*source, *target, spelled);
        target->setValue(settledKey, true);
        target->sync();
        if (target->status() != QSettings::NoError) return Moved::Failed;
        // Settled from here on, so these settings never copy again over newer ones.
        for (const auto &key : keys(*source)) source->remove(key);
        source->sync();
    }
    // A folder that couldn't move yet is tried again on the next launch.
    if (!moved) return Moved::Pending;
    target->remove(movingKey);
    target->sync();
    source.reset();
    if (isEmpty(from)) removeSettings(from);
    return Moved::Done;
}

bool settle(const Identity &identity) {
    std::unique_ptr<QSettings> settings(open(identity));
    settings->setValue(settledKey, true);
    settings->sync();
    return settings->status() == QSettings::NoError;
}

bool copy(const Identity &from, const Identity &to) {
    std::unique_ptr<QSettings> source(open(from)), target(open(to));
    if (source->status() != QSettings::NoError || target->status() != QSettings::NoError) return false;
    const auto moves = folderMoves(from, to);
    bool copied = true;
    // Replace the folders first, then point the copied settings into them.
    for (const auto &move : moves) QDir(move.second).removeRecursively();
    for (const auto &[old, now] : moves) copied = copyFolder(old, now) && copied;
    for (const auto &key : keys(*target)) target->remove(key);
    copyKeys(*source, *target, spellings(moves));
    target->remove(settledKey);
    target->remove(movingKey);
    target->setValue(copiedKey, true);
    target->sync();
    return copied && target->status() == QSettings::NoError;
}

bool wantsCopy(const Identity &identity) {
    std::unique_ptr<QSettings> settings(open(identity));
    return !settings->value(copiedKey).toBool() && keys(*settings).isEmpty();
}

Identity source() {
    std::unique_ptr<QSettings> settings(open(release()));
    return !settings->value(settledKey).toBool() && !isEmpty(legacy()) ? legacy() : release();
}

QString models() { return location(active, QStandardPaths::AppLocalDataLocation) + "/Models"; }

QString jobNotes() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/" + release().organization + "/Jobs";
}

QString credential() { return active.credential; }

QStringList credentialFallbacks() {
    if (isDev()) return {release().credential, legacy().credential};
    if (active.credential == release().credential) return {legacy().credential};
    return {};
}

bool movesCredentials() { return !isDev(); }
}
