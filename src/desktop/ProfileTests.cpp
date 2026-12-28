#include "Profile.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QUrl>
#include <memory>

#define CHECK(test) do { if (!(test)) { qCritical() << __LINE__ << #test; return 1; } } while (false)

static bool write(const QString &path, const QByteArray &bytes) {
    QFile file(path);
    return QDir().mkpath(QFileInfo(path).absolutePath()) && file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

static QByteArray read(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

static const QList<QStandardPaths::StandardLocation> folders{
    QStandardPaths::AppDataLocation, QStandardPaths::AppLocalDataLocation, QStandardPaths::CacheLocation};

static void erase(const Profile::Identity &identity) {
    std::unique_ptr<QSettings> settings(Profile::open(identity));
    settings->clear();
    settings->sync();
    const auto file = settings->fileName();
    settings.reset();
    if (QFileInfo(file).isFile()) QFile::remove(file);
    for (const auto type : folders) {
        const auto folder = Profile::location(identity, type);
        QDir(folder).removeRecursively();
        QDir().rmdir(QFileInfo(folder).absolutePath());
    }
}

static QVariant value(const Profile::Identity &identity, const QString &key) {
    std::unique_ptr<QSettings> settings(Profile::open(identity));
    return settings->value(key);
}

static void set(const Profile::Identity &identity, const QString &key, const QVariant &value) {
    std::unique_ptr<QSettings> settings(Profile::open(identity));
    settings->setValue(key, value);
    settings->sync();
}

// Runs every check with one settings format: INI files, or the platform's own, which is
// a plist on macOS and the registry on Windows.
static int check(QSettings::Format format, const QString &suffix) {
    using Profile::Moved;
    const Profile::Identity from{"PlayerProfileTestsOld" + suffix, "Old", format, "old"};
    const Profile::Identity to{"PlayerProfileTests" + suffix, "New", format, "new"};
    const Profile::Identity dev{"PlayerProfileTests" + suffix, "New Dev", format, "dev"};
    const Profile::Identity fresh{"PlayerProfileTests" + suffix, "Fresh", format, "fresh"};
    for (const auto &identity : {from, to, dev, fresh}) erase(identity);
    const auto oldData = Profile::location(from, QStandardPaths::AppDataLocation);
    const auto oldCache = Profile::location(from, QStandardPaths::CacheLocation);
    const auto oldModels = Profile::location(from, QStandardPaths::AppLocalDataLocation) + "/Models";
    const auto newData = Profile::location(to, QStandardPaths::AppDataLocation);
    const auto newCache = Profile::location(to, QStandardPaths::CacheLocation);
    const auto newModels = Profile::location(to, QStandardPaths::AppLocalDataLocation) + "/Models";
    CHECK(!oldData.isEmpty() && oldData != newData && oldCache != newCache);

    // The Windows installer registers Player under its settings key before the first launch.
    set(to, "Capabilities/ApplicationName", "Player");
    set(to, "StartMenu", 1);
    CHECK(Profile::isEmpty(to));

    const auto subtitle = oldData + "/Subtitles/a b.srt";
    const auto translation = oldCache + "/Translations/t.srt";
    CHECK(write(subtitle, "subtitle") && write(translation, "translation") && write(oldModels + "/m.bin", "model"));
    // Files already at the destination. The same size: the old one goes. Shorter, as an
    // interrupted move leaves one: the old one replaces it. Longer: both stay.
    CHECK(write(oldCache + "/same.txt", "abcd") && write(newCache + "/same.txt", "wxyz"));
    CHECK(write(oldCache + "/whole.txt", "the whole file") && write(newCache + "/whole.txt", "the w"));
    CHECK(write(oldCache + "/kept.txt", "x") && write(newCache + "/kept.txt", "a longer newer file"));
    {
        std::unique_ptr<QSettings> settings(Profile::open(from));
        settings->setValue("volume", 70);
        settings->setValue("subtitle", subtitle);
        settings->setValue("group/list", QStringList{subtitle, "/elsewhere.srt"});
        settings->setValue("record", QByteArray(R"({"external":[")" + QUrl::fromLocalFile(subtitle).toEncoded()
                                               + R"("],"translation":")" + translation.toUtf8() + R"("})"));
        settings->setValue("map", QVariantMap{{"path", translation}, {"count", 2}});
        // A sibling folder that only shares the name's beginning stays as it is.
        settings->setValue("sibling", oldData + "-backup/shot.png");
        // Generated and opened subtitles are saved by canonical path.
        const auto real = QFileInfo(subtitle).canonicalFilePath();
        settings->setValue("generated", real);
        settings->setValue("generatedRecord", QByteArray(R"({"path":")" + real.toUtf8() + R"(","url":")"
                                                         + QUrl::fromLocalFile(real).toEncoded() + R"("})"));
#if defined(Q_OS_MACOS) || defined(Q_OS_WIN)
        // The same folder spelled with different case.
        settings->setValue("otherCase", oldData.toLower() + "/Subtitles/a b.srt");
#endif
        settings->sync();
        CHECK(settings->status() == QSettings::NoError);
    }
    CHECK(Profile::move(from, to) == Moved::Done);
    {
        std::unique_ptr<QSettings> settings(Profile::open(to));
        CHECK(settings->value("volume").toInt() == 70);
        CHECK(settings->value("subtitle").toString() == newData + "/Subtitles/a b.srt");
        CHECK(settings->value("group/list").toStringList() == QStringList({newData + "/Subtitles/a b.srt", "/elsewhere.srt"}));
        const auto record = settings->value("record").toByteArray();
        CHECK(record.contains(QUrl::fromLocalFile(newData + "/Subtitles/a b.srt").toEncoded()));
        CHECK(record.contains((newCache + "/Translations/t.srt").toUtf8()));
        CHECK(!record.contains(oldData.toUtf8()) && !record.contains(QUrl::fromLocalFile(oldData).toEncoded()));
        const auto map = settings->value("map").toMap();
        CHECK(map.value("path").toString() == newCache + "/Translations/t.srt" && map.value("count").toInt() == 2);
        CHECK(settings->value("sibling").toString() == oldData + "-backup/shot.png");
        const auto moved = QFileInfo(newData + "/Subtitles/a b.srt").canonicalFilePath();
        CHECK(QFileInfo(settings->value("generated").toString()).canonicalFilePath() == moved);
        const auto generated = settings->value("generatedRecord").toByteArray();
        CHECK(generated.contains(moved.toUtf8()) && generated.contains(QUrl::fromLocalFile(moved).toEncoded()));
        CHECK(!generated.contains("PlayerProfileTestsOld"));
#if defined(Q_OS_MACOS) || defined(Q_OS_WIN)
        CHECK(settings->value("otherCase").toString() == newData + "/Subtitles/a b.srt");
#endif
        CHECK(settings->value("Capabilities/ApplicationName") == "Player" && settings->value("StartMenu").toInt() == 1);
        CHECK(settings->value("profile/settled").toBool() && !settings->contains("profile/moving"));
    }
    CHECK(read(newData + "/Subtitles/a b.srt") == "subtitle" && read(newModels + "/m.bin") == "model");
    CHECK(read(newCache + "/Translations/t.srt") == "translation");
    CHECK(read(newCache + "/same.txt") == "wxyz" && !QFileInfo::exists(oldCache + "/same.txt"));
    CHECK(read(newCache + "/whole.txt") == "the whole file" && !QFileInfo::exists(oldCache + "/whole.txt"));
    CHECK(read(newCache + "/kept.txt") == "a longer newer file" && read(oldCache + "/kept.txt") == "x");
    CHECK(!QFileInfo::exists(oldData) && !QFileInfo::exists(oldModels) && Profile::isEmpty(from));
    if (format == QSettings::IniFormat) {
        std::unique_ptr<QSettings> settings(Profile::open(from));
        CHECK(!QFileInfo::exists(settings->fileName()));
    }
    CHECK(QFile::remove(oldCache + "/kept.txt"));

    // Once settled, settings an older Player saves later stay where they are.
    set(from, "volume", 10);
    CHECK(Profile::move(from, to) == Moved::Done);
    CHECK(value(to, "volume").toInt() == 70 && value(from, "volume").toInt() == 10);
    erase(from);

    // A folder that couldn't move last time moves on the next launch.
    set(to, "profile/moving", true);
    CHECK(write(oldData + "/Subtitles/late.srt", "late"));
    CHECK(Profile::move(from, to) == Moved::Done);
    CHECK(read(newData + "/Subtitles/late.srt") == "late" && !QFileInfo::exists(oldData));
    CHECK(!value(to, "profile/moving").isValid() && value(to, "volume").toInt() == 70);

    // A profile that started without moving leaves the legacy one where it is.
    set(from, "volume", 20);
    CHECK(Profile::settle(fresh) && Profile::move(from, fresh) == Moved::Done);
    CHECK(Profile::isEmpty(fresh) && value(from, "volume").toInt() == 20);
    erase(from);
    erase(fresh);

    // Player Dev gets a copy of the settings and folders, pointing into its own folders.
    // The release build keeps its own, and registration stays with each edition.
    set(dev, "Capabilities/ApplicationName", "Player Dev");
    CHECK(Profile::wantsCopy(dev));
    const auto devData = Profile::location(dev, QStandardPaths::AppDataLocation);
    const auto devModels = Profile::location(dev, QStandardPaths::AppLocalDataLocation) + "/Models";
    const QByteArray large(17 * 1024 * 1024, 'm');
    CHECK(write(newModels + "/large.bin", large) && write(newCache + "/qmlcache/a.qmlc", "compiled"));
    CHECK(Profile::copy(to, dev));
    {
        std::unique_ptr<QSettings> copied(Profile::open(dev));
        CHECK(copied->value("volume").toInt() == 70);
        CHECK(copied->value("subtitle").toString() == devData + "/Subtitles/a b.srt");
        CHECK(copied->value("Capabilities/ApplicationName") == "Player Dev" && !copied->contains("StartMenu"));
        CHECK(!copied->contains("profile/settled") && copied->value("profile/copied").toBool());
    }
    CHECK(read(devData + "/Subtitles/a b.srt") == "subtitle" && read(devModels + "/m.bin") == "model");
    CHECK(read(devModels + "/large.bin") == large);
    CHECK(!QFileInfo::exists(Profile::location(dev, QStandardPaths::CacheLocation) + "/qmlcache"));
    CHECK(read(newData + "/Subtitles/a b.srt") == "subtitle" && value(to, "subtitle").toString() == newData + "/Subtitles/a b.srt");
    CHECK(!Profile::wantsCopy(dev));
    // A file Player Dev changes stays its own.
    CHECK(write(devData + "/Subtitles/a b.srt", "changed in dev") && read(newData + "/Subtitles/a b.srt") == "subtitle");
    // Copying again replaces what Player Dev changed.
    set(dev, "volume", 5);
    CHECK(write(devData + "/devOnly.txt", "dev"));
    CHECK(Profile::copy(to, dev));
    CHECK(value(dev, "volume").toInt() == 70 && !QFileInfo::exists(devData + "/devOnly.txt"));
    CHECK(read(devData + "/Subtitles/a b.srt") == "subtitle" && value(dev, "Capabilities/ApplicationName") == "Player Dev");
    for (const auto &identity : {from, to, dev, fresh}) erase(identity);

#ifndef Q_OS_WIN
    // A profile folder replaced with a link to another folder moves as the link. On Windows,
    // QFile::link makes a shortcut rather than a symlink.
    QTemporaryDir elsewhere;
    CHECK(elsewhere.isValid() && write(elsewhere.filePath("Subtitles/b.srt"), "linked"));
    CHECK(QDir().mkpath(QFileInfo(oldData).absolutePath()) && QFile::link(elsewhere.path(), oldData));
    set(from, "volume", 30);
    CHECK(Profile::move(from, to) == Moved::Done);
    CHECK(read(newData + "/Subtitles/b.srt") == "linked" && !QFileInfo(oldData).isSymLink());
    CHECK(QFile::remove(newData));
    for (const auto &identity : {from, to, dev, fresh}) erase(identity);
#endif
    return 0;
}

int main(int argc, char **argv) {
#ifdef Q_OS_LINUX
    // A home folder reached through a link, as on Fedora Atomic, so canonical paths differ.
    QTemporaryDir home;
    const auto linkedHome = home.path() + "/linked";
    if (!home.isValid() || !QDir().mkpath(home.path() + "/real") || !QFile::link(home.path() + "/real", linkedHome)) return 1;
    qputenv("HOME", QFile::encodeName(linkedHome));
#endif
    QCoreApplication app(argc, argv);
    QStandardPaths::setTestModeEnabled(true);
    QTemporaryDir ini;
    if (!ini.isValid()) return 1;
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, ini.path());
    if (const int failed = check(QSettings::IniFormat, "Ini")) return failed;
    if (const int failed = check(QSettings::NativeFormat, "Native")) return failed;

    // The editions and the names they keep.
    CHECK(Profile::release().organization == "406labs" && Profile::release().application == "Player");
    CHECK(Profile::dev().application == "Player Dev" && Profile::legacy().application == "PlayerQt");
    CHECK(Profile::release().credential == "com.406labs.player" && Profile::dev().credential == "com.406labs.player.dev");
    CHECK(!Profile::isDev() && Profile::credentialFallbacks() == QStringList{Profile::legacy().credential});
    CHECK(Profile::movesCredentials());
    Profile::apply(Profile::dev());
    CHECK(Profile::isDev() && QCoreApplication::applicationName() == "Player Dev" && !Profile::movesCredentials());
    CHECK(Profile::credentialFallbacks() == QStringList({Profile::release().credential, Profile::legacy().credential}));
    // A copy of the notes would let Player Dev delete the folders Player is using.
    for (const auto &identity : {Profile::release(), Profile::dev(), Profile::legacy()})
        for (const auto type : folders) CHECK(!Profile::jobNotes().startsWith(Profile::location(identity, type) + "/"));
    // Each edition keeps its own models.
    CHECK(Profile::models() == Profile::location(Profile::dev(), QStandardPaths::AppLocalDataLocation) + "/Models");
    qInfo("PASS profiles move, copy and keep each edition apart");
    return 0;
}
