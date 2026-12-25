#include "Profile.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QUrl>
#include <memory>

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

// Set while a move copies settings, so an interrupted one finishes on the next launch.
const QString movingKey = QStringLiteral("profile/moving");

using Moves = QList<QPair<QString, QString>>;

// On Windows, Player's default app registration lives in the same registry key as its
// settings, and its installer writes it before Player first runs. It isn't a setting: it
// never makes a profile look used, never moves or copies, and survives a copy.
const QString registration = QStringLiteral("Capabilities/");

QStringList keys(QSettings &settings) {
    auto all = settings.allKeys();
    all.removeIf([](const QString &key) { return key.startsWith(registration); });
    return all;
}

// The folders each profile owns. Windows keeps roaming and local data apart.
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

// Saved paths and file URLs, in every spelling a record might hold.
Moves spellings(const Moves &moves) {
    Moves all;
    for (const auto &[old, now] : moves) {
        all.append({old, now});
        all.append({QDir::toNativeSeparators(old), QDir::toNativeSeparators(now)});
        all.append({QUrl::fromLocalFile(old).toString(), QUrl::fromLocalFile(now).toString()});
        all.append({QString::fromUtf8(QUrl::fromLocalFile(old).toEncoded()),
                    QString::fromUtf8(QUrl::fromLocalFile(now).toEncoded())});
    }
    // Each spelling once, longest first, so a shorter one never splits a longer one.
    Moves unique;
    for (const auto &move : all) if (!unique.contains(move)) unique.append(move);
    std::sort(unique.begin(), unique.end(), [](const auto &a, const auto &b) { return a.first.size() > b.first.size(); });
    return unique;
}

QVariant rewrite(const QVariant &value, const Moves &moves) {
    switch (value.typeId()) {
    case QMetaType::QString: {
        auto text = value.toString();
        for (const auto &[old, now] : moves) text.replace(old, now);
        return text;
    }
    case QMetaType::QByteArray: {
        // Playback records are JSON kept as bytes.
        auto bytes = value.toByteArray();
        for (const auto &[old, now] : moves) bytes.replace(old.toUtf8(), now.toUtf8());
        return bytes;
    }
    case QMetaType::QStringList: {
        auto list = value.toStringList();
        for (auto &text : list) text = rewrite(text, moves).toString();
        return list;
    }
    case QMetaType::QVariantList: {
        auto list = value.toList();
        for (auto &item : list) item = rewrite(item, moves);
        return list;
    }
    case QMetaType::QVariantMap: {
        auto map = value.toMap();
        for (auto &item : map) item = rewrite(item, moves);
        return map;
    }
    default:
        return value;
    }
}

bool moveFile(const QString &from, const QString &to) {
    // QFile::rename copies and removes when the two are on different volumes.
    if (QFileInfo::exists(to) || QFileInfo(to).isSymLink()) return QFile::remove(from);
    return QFile::rename(from, to);
}

// Moves a folder, merging it into one already there. What's already there wins.
bool moveFolder(const QString &from, const QString &to) {
    const QFileInfo source(from);
    if (!source.isDir() || source.isSymLink()) return true;
    if (!QFileInfo::exists(to) && QDir().mkpath(QFileInfo(to).absolutePath()) && QDir().rename(from, to)) return true;
    if (!QDir().mkpath(to)) return false;
    bool moved = true;
    const auto entries = QDir(from).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
    for (const auto &entry : entries) {
        const auto target = to + "/" + entry.fileName();
        moved = (entry.isDir() && !entry.isSymLink() ? moveFolder(entry.filePath(), target)
                                                     : moveFile(entry.filePath(), target)) && moved;
    }
    return QDir().rmdir(from) && moved;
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

void copyKeys(QSettings &from, QSettings &to, const Moves &moves) {
    for (const auto &key : keys(from)) to.setValue(key, rewrite(from.value(key), moves));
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

bool move(const Identity &from, const Identity &to) {
    std::unique_ptr<QSettings> source(open(from)), target(open(to));
    const bool resuming = target->value(movingKey).toBool();
    const auto moves = folderMoves(from, to);
    bool legacyFolders = false;
    for (const auto &move : moves) legacyFolders = legacyFolders || QFileInfo(move.first).isDir();
    const bool legacySettings = !keys(*source).isEmpty();
    if (!legacySettings && !legacyFolders) {
        if (resuming) target->remove(movingKey);
        return true;
    }
    // A profile already in use stays as it is.
    if (!resuming && !keys(*target).isEmpty()) return true;
    if (source->status() != QSettings::NoError || target->status() != QSettings::NoError) return false;
    target->setValue(movingKey, true);
    target->sync();
    bool moved = true;
    // Folders first, so the settings never point to files that haven't arrived.
    for (const auto &[old, now] : moves) {
        moved = moveFolder(old, now) && moved;
        prune(old, from.organization);
    }
    if (legacySettings) {
        copyKeys(*source, *target, spellings(moves));
        target->sync();
        if (target->status() != QSettings::NoError) return false;
        for (const auto &key : keys(*source)) source->remove(key);
        source->sync();
        if (source->status() != QSettings::NoError) {
            // Never copy these settings again over ones Player has used since.
            target->remove(movingKey);
            target->sync();
            return false;
        }
    }
    // A folder that couldn't move yet is tried again on the next launch.
    if (!moved) return false;
    target->remove(movingKey);
    target->sync();
    source.reset();
    removeSettings(from);
    return target->status() == QSettings::NoError;
}

bool copy(const Identity &from, const Identity &to) {
    std::unique_ptr<QSettings> source(open(from)), target(open(to));
    if (source->status() != QSettings::NoError) return false;
    for (const auto &key : keys(*target)) target->remove(key);
    copyKeys(*source, *target, {});
    target->remove(movingKey);
    target->sync();
    return target->status() == QSettings::NoError;
}

Identity source() { return isEmpty(release()) && !isEmpty(legacy()) ? legacy() : release(); }

QString models() {
    if (!isDev()) return location(active, QStandardPaths::AppLocalDataLocation) + "/Models";
    const auto shared = location(release(), QStandardPaths::AppLocalDataLocation) + "/Models";
    const auto old = location(legacy(), QStandardPaths::AppLocalDataLocation) + "/Models";
    return !QFileInfo(shared).isDir() && QFileInfo(old).isDir() ? old : shared;
}

QString credential() { return active.credential; }

QStringList credentialFallbacks() {
    if (isDev()) return {release().credential, legacy().credential};
    if (active.credential == release().credential) return {legacy().credential};
    return {};
}

bool movesCredentials() { return !isDev(); }
}
