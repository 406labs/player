#include "SwiftPreferences.h"
#include "SwiftHistory.h"
#include "PlaybackStore.h"
#include <QCryptographicHash>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QRegularExpression>
#include <QSettings>
#include <QTemporaryDir>
#include <QStandardPaths>

namespace {
constexpr auto journalKey = "migration/profileV1";
constexpr auto historyKey = "history/recent";

QByteArray hashValue(const QVariant &value) {
    const auto bytes = value.metaType().id() == QMetaType::QVariantMap
        ? QJsonDocument::fromVariant(value).toJson(QJsonDocument::Compact) : value.toByteArray();
    return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex();
}

bool flush(QSettings &settings) {
    settings.sync();
    return settings.status() == QSettings::NoError;
}

// The only key changed in place is history. Preserve its exact original bytes.
// Values edited after migration always win over the rollback.
int undo(QSettings &settings) {
    const auto journal = QJsonDocument::fromJson(settings.value(journalKey).toByteArray()).object();
    const auto hashes = journal["hashes"].toObject();
    if (hashes.isEmpty()) {
        qCritical("No usable profile migration journal");
        return 2;
    }
    int retained = 0;
    for (auto it = hashes.begin(); it != hashes.end(); ++it) {
        const auto key = it.key();
        if (!settings.contains(key)) continue;
        if (hashValue(settings.value(key)) != it.value().toString().toLatin1()) {
            // Playing a single file rewrites the whole recent list. Remove only
            // untouched imported rows, keeping newly opened or updated ones.
            if (key == historyKey) {
                const auto recent = QJsonDocument::fromJson(settings.value(key).toByteArray());
                const auto added = journal["addedHistory"].toArray();
                QJsonArray keep;
                for (const auto &row : recent.array())
                    if (!added.contains(row)) keep.append(row);
                if (keep.size() < recent.array().size())
                    settings.setValue(key, QJsonDocument(keep).toJson(QJsonDocument::Compact));
            }
            ++retained;
            continue;
        }
        if (key == historyKey && journal.contains("previousHistory"))
            settings.setValue(key, QByteArray::fromBase64(journal["previousHistory"].toString().toLatin1()));
        else
            settings.remove(key);
    }
    if (!flush(settings)) return 1;
    settings.remove(journalKey);
    if (!flush(settings)) return 1;
    qInfo() << "Rolled back profile import. Edited values preserved:" << retained;
    return 0;
}

bool stage(const QDir &source, QSettings &stage, QSettings &destination, bool noPreferences) {
    const auto prefs = source.filePath("Preferences.plist");
    QFile history(source.filePath("History.json"));
    const QDir playback(source.filePath("Playback"));
    if (QFileInfo(prefs).isSymLink() || QFileInfo(history).isSymLink() || QFileInfo(playback.path()).isSymLink()
        || !playback.exists() || !playback.isReadable() || !history.open(QIODevice::ReadOnly)
        || (!noPreferences && !importSwiftPreferences(prefs, stage))) return false;

    const auto doc = QJsonDocument::fromJson(history.readAll());
    const auto existing = QJsonDocument::fromJson(destination.value(historyKey, QByteArray("[]")).toByteArray());
    if (!doc.isArray() || !existing.isArray()) return false;
    auto rows = existing.array();
    QSet<QString> seen;
    for (QJsonValue row : rows) seen.insert(row["path"].toString());
    // Two old locations can resolve to the same file after a move. Keep
    // the most recent row while still rejecting malformed history.
    bool valid = false;
    const auto recent = swiftHistory(doc.array(), 50, &valid);
    if (!valid || doc.array().size() > 50) return false;
    for (const auto &item : recent) {
        if (rows.size() >= 50) break;
        if (!seen.contains(item.toMap()["path"].toString())) rows.append(QJsonValue::fromVariant(item));
    }
    if (rows.size() > existing.array().size())
        stage.setValue(historyKey, QJsonDocument(rows).toJson(QJsonDocument::Compact));

    // Keep all playback records addressable, even those whose volumes are offline.
    const QRegularExpression validName("^[a-f0-9]{64}[.]json$");
    const auto records = playback.entryInfoList({"*.json"}, QDir::Files | QDir::System);
    for (const auto &file : records) {
        QFile record(file.filePath());
        if (!validName.match(file.fileName()).hasMatch() || file.isSymLink() || !file.isFile()
            || !record.open(QIODevice::ReadOnly)) return false;
        const auto bytes = record.readAll();
        if (!PlaybackStore::canRoundTrip(bytes)) return false;
        stage.setValue("swiftRecords/" + file.completeBaseName(), bytes);
    }
    if (!records.isEmpty()) stage.setValue("swiftRecords/available", true);
    qInfo() << "Playback records validated:" << records.size()
            << "Recent files added:" << rows.size() - existing.array().size();
    return flush(stage);
}
}

int migrateProfile(const QString &directory, bool rollback, bool noPreferences) {
    QSettings destination;
    destination.setFallbacksEnabled(false);
    if (!QDir().mkpath(QFileInfo(destination.fileName()).absolutePath())) return 1;
    QLockFile lock(destination.fileName() + ".migration-lock");
    if (!lock.tryLock(0) || !flush(destination)) {
        qCritical("Cannot lock or read the Player Qt profile");
        return 1;
    }
    if (rollback) return undo(destination);
    if (destination.contains(journalKey)) {
        qCritical("A profile import already exists. Use --rollback-profile before retrying.");
        return 2;
    }
    QTemporaryDir temp;
    if (!temp.isValid() || directory.isEmpty()) return 2;
    QSettings staged(temp.filePath("staged.ini"), QSettings::IniFormat);
    if (!stage(QDir(directory), staged, destination, noPreferences)) {
        qCritical("Invalid Swift profile copy. Check Preferences.plist, History.json and Playback/.");
        return 2;
    }
    QJsonObject hashes;
    for (const auto &key : staged.allKeys()) {
        if (key != historyKey && destination.contains(key)) continue;
        hashes[key] = QString::fromLatin1(hashValue(staged.value(key)));
    }
    if (hashes.isEmpty()) return 0;
    QJsonObject journal{{"hashes", hashes}, {"pending", true}};
    if (hashes.contains(historyKey)) {
        const auto original = destination.value(historyKey).toByteArray();
        if (destination.contains(historyKey))
            journal["previousHistory"] = QString::fromLatin1(original.toBase64());
        const auto existingCount = QJsonDocument::fromJson(original).array().size();
        auto added = QJsonDocument::fromJson(staged.value(historyKey).toByteArray()).array();
        for (qsizetype i = 0; i < existingCount; ++i) added.removeFirst();
        journal["addedHistory"] = added;
    }

    // Write-ahead journal. If interrupted, rollback ignores keys never written.
    destination.setValue(journalKey, QJsonDocument(journal).toJson(QJsonDocument::Compact));
    if (!flush(destination)) return 1;
    for (auto it = hashes.begin(); it != hashes.end(); ++it)
        destination.setValue(it.key(), staged.value(it.key()));
    if (!flush(destination)) {
        qCritical("Incomplete import. Retry with --rollback-profile.");
        return 1;
    }
    journal.remove("pending");
    destination.setValue(journalKey, QJsonDocument(journal).toJson(QJsonDocument::Compact));
    if (!flush(destination)) return 1;
    qInfo() << "Profile values imported:" << hashes.size();
    return 0;
}

LegacyProfile LegacyProfile::installed() {
#ifdef Q_OS_MACOS
    return {QDir::home().filePath("Library/Application Support/Player"),
            QDir::home().filePath("Library/Preferences/com.406labs.player.plist")};
#else
    return {QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/Player",
            QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/Player.plist"};
#endif
}

bool LegacyProfile::available() const {
    return QFileInfo::exists(preferences) || QFileInfo::exists(data + "/History.json")
        || QFileInfo::exists(data + "/Playback");
}

bool shouldOfferImport(const LegacyProfile &profile) {
    QSettings destination;
    destination.setFallbacksEnabled(false);
    return destination.allKeys().isEmpty() && destination.status() == QSettings::NoError && profile.available();
}

bool recoverInterruptedImport() {
    QSettings settings;
    settings.setFallbacksEnabled(false);
    const auto journal = QJsonDocument::fromJson(settings.value(journalKey).toByteArray()).object();
    return !journal["pending"].toBool() || migrateProfile({}, true) == 0;
}

// Keep live preferences out of QSettings' writable import path. Work on
// private copies, leaving the previous app and its profile ready for rollback.
int importInstalledProfile(const LegacyProfile &profile) {
    QTemporaryDir snapshot;
    if (!snapshot.isValid() || !profile.available() || QFileInfo(profile.data).isSymLink()) return 1;
    const auto prefs = snapshot.filePath("Preferences.plist");
    const auto history = snapshot.filePath("History.json");
    const QDir records(profile.data + "/Playback");
    if (QFileInfo(profile.preferences).isSymLink() || QFileInfo(records.path()).isSymLink()
        || QFileInfo(profile.data + "/History.json").isSymLink()) return 1;
    if (QFileInfo::exists(profile.preferences) && !QFile::copy(profile.preferences, prefs)) return 1;
    if (QFileInfo::exists(profile.data + "/History.json")) {
        if (!QFile::copy(profile.data + "/History.json", history)) return 1;
    } else {
        QFile empty(history);
        if (!empty.open(QIODevice::WriteOnly) || empty.write("[]") != 2) return 1;
    }
    if (!QDir(snapshot.path()).mkdir("Playback")) return 1;
    if (records.exists()) {
        if (!records.isReadable()) return 1;
        for (const auto &file : records.entryInfoList({"*.json"}, QDir::Files | QDir::System)) {
            if (!file.isFile() || file.isSymLink()
                || !QFile::copy(file.filePath(), snapshot.filePath("Playback/" + file.fileName()))) return 1;
        }
    }
    return migrateProfile(snapshot.path(), false, !QFileInfo::exists(prefs));
}
