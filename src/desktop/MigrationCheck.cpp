#include "SwiftPreferences.h"
#include "SwiftHistory.h"
#include "History.h"
#include "PlaybackStore.h"
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSettings>

// main() selects a temporary settings directory before calling. No engine,
// network clients, Finder integration or video decoders are created here.
int checkMigration(const QString &directory) {
    QDir copies(directory);
    QFile history(copies.filePath("History.json"));
    const auto preferences = copies.filePath("Preferences.plist");
    const auto playback = copies.filePath("Playback");
    if (!QFileInfo(playback).isDir() || !history.open(QIODevice::ReadOnly)) {
        qCritical("Expected copies of History.json, Playback/ and Preferences.plist");
        return 2;
    }
    const auto original = QJsonDocument::fromJson(history.readAll());
    const auto expected = swiftHistory(original.array(), 50).size();
    QSettings destination;
    const LegacyProfile profile{directory, preferences};
    if (!original.isArray() || !shouldOfferImport(profile) || importInstalledProfile(profile) != 0
        || shouldOfferImport(profile) || !recoverInterruptedImport()
        || QJsonDocument::fromJson(destination.value("history/recent").toByteArray()).array().size() != expected
        || migrateProfile({}, true) != 0 || !destination.allKeys().isEmpty()) {
        qCritical("First-launch import and rollback rehearsal failed");
        return 2;
    }
    qInfo("First-launch import and rollback passed");
    if (!importSwiftPreferences(preferences, destination)) {
        qCritical("Invalid history or unsupported preferences");
        return 2;
    }
    int incompatible = 0;
    const auto records = QDir(playback).entryInfoList({"*.json"}, QDir::Files);
    for (const auto &entry : records) {
        QFile record(entry.filePath());
        if (entry.isSymLink() || !record.open(QIODevice::ReadOnly) || !PlaybackStore::canRoundTrip(record.readAll()))
            ++incompatible;
    }
    qInfo() << "playback_records" << records.size() << "incompatible_or_changed" << incompatible;
    qputenv("PLAYER_QT_IMPORT_HISTORY", history.fileName().toUtf8());
    qputenv("PLAYER_QT_IMPORT_PLAYBACK", playback.toUtf8());
    History first;
    const auto rows = destination.value("history/recent").toByteArray();
    const auto items = QJsonDocument::fromJson(rows).array();
    int unavailable = 0, matched = 0, noRecord = 0, mismatch = 0;
    PlaybackStore store;
    for (auto row : items) {
        const auto path = row.toObject()["path"].toString();
        if (!QFileInfo(path).isFile()) { ++unavailable; continue; }
        const auto record = store.load(path);
        if (!record.hasSavedData()) { ++noRecord; continue; }
        if (!store.save(path, record)) return 1;
        qunsetenv("PLAYER_QT_IMPORT_PLAYBACK");
        const auto saved = store.load(path);
        qputenv("PLAYER_QT_IMPORT_PLAYBACK", playback.toUtf8());
        if (!saved.hasSavedData() || saved.duration != record.duration || saved.position != record.position
            || saved.bookmarks != record.bookmarks || saved.subtitleKey != record.subtitleKey
            || saved.audioKey != record.audioKey || saved.externalSubtitles != record.externalSubtitles)
            ++mismatch;
        else ++matched;
    }
    const auto keys = destination.allKeys();
    History second;
    if (!importSwiftPreferences(preferences, destination) || keys != destination.allKeys()
        || rows != destination.value("history/recent").toByteArray()) return 1;
    const auto style = destination.value("playbackSettings/appearance").toMap();
    qInfo() << "history_rows" << original.array().size() << "imported" << items.size()
            << "unavailable" << unavailable << "without_local_record" << noRecord
            << "round_trips" << matched << "mismatches" << mismatch
            << "custom_themes" << style.value("custom").toList().size();
    if (incompatible || mismatch || items.size() != expected || unavailable || noRecord) {
        qWarning("Incomplete migration. Original data has not been changed.");
        return 1;
    }
    return 0;
}
