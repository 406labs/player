#include "SwiftPreferences.h"
#include "PlaybackStore.h"
#include "SwiftHistory.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSettings>
#include <QTemporaryDir>
#include <QUrl>

#define CHECK(test) do { if (!(test)) { qCritical() << __LINE__ << #test; return 1; } } while (false)

static QString digest(const QString &path) {
    return QString::fromLatin1(QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha256).toHex());
}

static bool write(const QString &path, const QByteArray &bytes) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir copy;
    CHECK(copy.isValid());
    app.setOrganizationName("MigrationTests");
    app.setApplicationName("Isolated");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, copy.path());
    qunsetenv("PLAYER_QT_IMPORT_PLAYBACK");
#ifdef Q_OS_LINUX
    CHECK(write(copy.filePath("Preferences.plist"), R"(<plist><dict>
        <key>appearancePreferences</key><dict><key>skin</key><string>Paper</string></dict>
        <key>playbackPreferences</key><dict><key>volume</key><real>88</real></dict></dict></plist>)"));
#else
    QSettings source(copy.filePath("Preferences.plist"), QSettings::NativeFormat);
    source.setValue("appearancePreferences", QVariantMap{{"themeVersion", 3}, {"skin", "Paper"}});
    source.setValue("playbackPreferences", QVariantMap{{"volume", 88}});
    source.sync();
#endif
    const auto media = copy.filePath("Offline.mkv");
    const auto older = copy.filePath("NotInHistory.mkv");
    const auto previous = QByteArray(R"([{"path":"/Existing.mkv","position":17}])");
    const auto history = QJsonDocument(QJsonArray{
        QJsonObject{{"url", "file:///Existing.mkv"}, {"position", 1}},
        QJsonObject{{"url", QUrl::fromLocalFile(media).toString()}, {"position", 30}}
    }).toJson();
    CHECK(write(copy.filePath("History.json"), history));
    CHECK(QDir(copy.path()).mkdir("Playback"));
    auto record = [&](const QString &file) { return copy.filePath("Playback/" + digest(file) + ".json"); };
    const auto valid = QByteArray(R"({"version":1,"position":30,"duration":100,"externalSubtitles":[],"syncByTrack":{}})");
    CHECK(write(record(media), valid));
    CHECK(write(record(older), "{"));
    QSettings settings;
    const LegacyProfile installed{copy.path(), copy.filePath("Preferences.plist")};
    CHECK(shouldOfferImport(installed));
    CHECK(importInstalledProfile(installed) != 0 && shouldOfferImport(installed));
    CHECK(write(record(older), valid));
    CHECK(importInstalledProfile(installed) == 0 && !shouldOfferImport(installed));
    CHECK(recoverInterruptedImport() && settings.value("volume").toInt() == 88);
    auto journal = QJsonDocument::fromJson(settings.value("migration/profileV1").toByteArray()).object();
    journal["pending"] = true;
    settings.setValue("migration/profileV1", QJsonDocument(journal).toJson());
    settings.remove("volume");
    CHECK(recoverInterruptedImport() && shouldOfferImport(installed));
    CHECK(write(record(older), "{"));
    settings.setValue("volume", 25);
    CHECK(!shouldOfferImport(installed));
    settings.setValue("history/recent", previous);
    const auto initialKeys = settings.allKeys();
    CHECK(migrateProfile(copy.path(), false) == 2 && settings.allKeys() == initialKeys);
    CHECK(write(record(older), valid));
    CHECK(migrateProfile(copy.path(), false) == 0);
    CHECK(migrateProfile(copy.path(), false) == 2);
    CHECK(settings.value("volume").toInt() == 25);
    CHECK(settings.value("playbackSettings/appearance").toMap()["selected"] == 2);
    const auto rows = QJsonDocument::fromJson(settings.value("history/recent").toByteArray()).array();
    CHECK(rows.size() == 2 && rows[0]["position"] == 17 && rows[1]["path"] == media);
    PlaybackStore store;
    CHECK(write(older, "mounted"));
    CHECK(store.load(older).position == 30);
    CHECK(migrateProfile({}, true) == 0);
    CHECK(settings.allKeys() == initialKeys && settings.value("history/recent").toByteArray() == previous);
    CHECK(store.load(older).position == 0);
    CHECK(migrateProfile(copy.path(), false) == 0);
    // Simulate a partial write, a later user change, and a native playback save.
    settings.remove("segments/limit");
    settings.setValue("completion", "never");
    auto updated = rows;
    updated.prepend(QJsonObject{{"path", "/New.mkv"}});
    settings.setValue("history/recent", QJsonDocument(updated).toJson());
    auto played = store.load(older);
    played.updateProgress(52, 100);
    CHECK(store.save(older, played));
    CHECK(migrateProfile({}, true) == 0);
    CHECK(settings.value("completion") == "never" && store.load(older).position == 52);
    CHECK(store.load(media).position == 0 && !settings.contains("segments/limit"));
    updated.removeLast();
    CHECK(QJsonDocument::fromJson(settings.value("history/recent").toByteArray()).array() == updated);
    QFile original(record(older));
    CHECK(original.open(QIODevice::ReadOnly) && original.readAll() == valid);
#ifdef Q_OS_MACOS
    // A real Finder bookmark follows a local rename.
    const auto before = QUrl::fromLocalFile(older);
    auto fileUrl = before.toCFURL();
    auto bookmark = CFURLCreateBookmarkData(nullptr, fileUrl, 0, nullptr, nullptr, nullptr);
    CFRelease(fileUrl);
    CHECK(bookmark);
    const auto encoded = QByteArray::fromCFData(bookmark).toBase64();
    CFRelease(bookmark);
    const auto moved = copy.filePath("Moved.mkv");
    CHECK(QFile::rename(older, moved));
    const auto converted = swiftHistory(QJsonArray{
        QJsonObject{{"url", before.toString()}, {"bookmark", QString::fromLatin1(encoded)}, {"lastPlayed", 2}},
        QJsonObject{{"url", QUrl::fromLocalFile(media).toString()}, {"bookmark","invalid!"}}
    }, 50);
    CHECK(converted.size() == 2 && QFileInfo(converted.first().toMap()["path"].toString()) == QFileInfo(moved));
    CHECK(converted.last().toMap()["path"] == media);
    settings.clear();
    const auto relocated = QJsonDocument(QJsonArray{
        QJsonObject{{"url", before.toString()}, {"bookmark", QString::fromLatin1(encoded)}, {"lastPlayed", 2}, {"position", 42}},
        QJsonObject{{"url", QUrl::fromLocalFile(QFileInfo(moved).canonicalFilePath()).toString()}, {"lastPlayed", 1}}
    }).toJson();
    CHECK(write(copy.filePath("History.json"), relocated));
    CHECK(importInstalledProfile(installed) == 0);
    const auto merged = QJsonDocument::fromJson(settings.value("history/recent").toByteArray()).array();
    CHECK(merged.size() == 1 && merged.first()["position"] == 42);
    CHECK(migrateProfile({}, true) == 0 && settings.allKeys().isEmpty());
#endif
    return 0;
}
