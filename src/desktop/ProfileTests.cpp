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
    for (const auto type : folders) QDir(Profile::location(identity, type)).removeRecursively();
}

// Runs every check with one settings format: INI files, or the platform's own, which is
// a plist on macOS and the registry on Windows.
static int check(QSettings::Format format, const QString &suffix) {
    const Profile::Identity from{"PlayerProfileTestsOld" + suffix, "Old", format, "old"};
    const Profile::Identity to{"PlayerProfileTests" + suffix, "New", format, "new"};
    const Profile::Identity dev{"PlayerProfileTests" + suffix, "New Dev", format, "dev"};
    for (const auto &identity : {from, to, dev}) erase(identity);
    const auto oldData = Profile::location(from, QStandardPaths::AppDataLocation);
    const auto oldCache = Profile::location(from, QStandardPaths::CacheLocation);
    const auto oldModels = Profile::location(from, QStandardPaths::AppLocalDataLocation) + "/Models";
    const auto newData = Profile::location(to, QStandardPaths::AppDataLocation);
    const auto newCache = Profile::location(to, QStandardPaths::CacheLocation);
    const auto newModels = Profile::location(to, QStandardPaths::AppLocalDataLocation) + "/Models";
    CHECK(!oldData.isEmpty() && oldData != newData && oldCache != newCache);

    // Nothing to move leaves the new profile empty.
    CHECK(Profile::move(from, to) && Profile::isEmpty(to));

    const auto subtitle = oldData + "/Subtitles/a b.srt";
    const auto translation = oldCache + "/Translations/t.srt";
    CHECK(write(subtitle, "subtitle") && write(translation, "old translation") && write(oldModels + "/m.bin", "model"));
    // The Windows installer registers Player under its settings key before the first launch.
    {
        std::unique_ptr<QSettings> settings(Profile::open(to));
        settings->setValue("Capabilities/ApplicationName", "Player");
        settings->sync();
    }
    CHECK(Profile::isEmpty(to));
    // A file already in the new profile wins over the one that moves.
    CHECK(write(newCache + "/Translations/t.srt", "new translation"));
    {
        std::unique_ptr<QSettings> settings(Profile::open(from));
        settings->setValue("volume", 70);
        settings->setValue("subtitle", subtitle);
        settings->setValue("group/list", QStringList{subtitle, "/elsewhere.srt"});
        settings->setValue("record", QByteArray(R"({"external":[")" + QUrl::fromLocalFile(subtitle).toEncoded()
                                               + R"("],"translation":")" + translation.toUtf8() + R"("})"));
        settings->setValue("map", QVariantMap{{"path", translation}, {"count", 2}});
        settings->sync();
        CHECK(settings->status() == QSettings::NoError);
    }
    CHECK(Profile::move(from, to));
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
        CHECK(!settings->contains("profile/moving") && settings->value("Capabilities/ApplicationName") == "Player");
    }
    CHECK(read(newData + "/Subtitles/a b.srt") == "subtitle" && read(newModels + "/m.bin") == "model");
    CHECK(read(newCache + "/Translations/t.srt") == "new translation");
    CHECK(!QFileInfo::exists(oldData) && !QFileInfo::exists(oldCache) && !QFileInfo::exists(oldModels));
    CHECK(Profile::isEmpty(from));
    if (format == QSettings::IniFormat) {
        std::unique_ptr<QSettings> settings(Profile::open(from));
        CHECK(!QFileInfo::exists(settings->fileName()));
    }

    // Once the new profile is in use, settings an older Player saved later stay where they are.
    {
        std::unique_ptr<QSettings> settings(Profile::open(from));
        settings->setValue("volume", 10);
        settings->sync();
    }
    CHECK(Profile::move(from, to));
    {
        std::unique_ptr<QSettings> moved(Profile::open(to)), left(Profile::open(from));
        CHECK(moved->value("volume").toInt() == 70 && left->value("volume").toInt() == 10);
        left->clear();
        left->sync();
    }

    // A folder that couldn't move last time moves on the next launch.
    {
        std::unique_ptr<QSettings> settings(Profile::open(to));
        settings->setValue("profile/moving", true);
        settings->sync();
    }
    CHECK(write(oldData + "/Subtitles/late.srt", "late"));
    CHECK(Profile::move(from, to));
    CHECK(read(newData + "/Subtitles/late.srt") == "late" && !QFileInfo::exists(oldData));
    {
        std::unique_ptr<QSettings> settings(Profile::open(to));
        CHECK(!settings->contains("profile/moving") && settings->value("volume").toInt() == 70);
    }

    // Player Dev gets a copy and the source keeps its own. Registration stays with each edition.
    {
        std::unique_ptr<QSettings> settings(Profile::open(dev));
        settings->setValue("Capabilities/ApplicationName", "Player Dev");
        settings->sync();
    }
    CHECK(Profile::isEmpty(dev) && Profile::copy(to, dev));
    {
        std::unique_ptr<QSettings> copied(Profile::open(dev)), source(Profile::open(to));
        CHECK(copied->value("volume").toInt() == 70 && copied->value("subtitle") == source->value("subtitle"));
        CHECK(copied->value("Capabilities/ApplicationName") == "Player Dev");
        copied->setValue("volume", 5);
        copied->setValue("devOnly", true);
        copied->sync();
        CHECK(source->value("volume").toInt() == 70 && !source->contains("devOnly"));
    }
    // Copying again replaces what Player Dev changed.
    CHECK(Profile::copy(to, dev));
    {
        std::unique_ptr<QSettings> copied(Profile::open(dev));
        CHECK(copied->value("volume").toInt() == 70 && !copied->contains("devOnly"));
        CHECK(copied->value("Capabilities/ApplicationName") == "Player Dev");
    }
    for (const auto &identity : {from, to, dev}) erase(identity);
    return 0;
}

int main(int argc, char **argv) {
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
    // Player Dev uses the release build's models.
    CHECK(Profile::models() == Profile::location(Profile::release(), QStandardPaths::AppLocalDataLocation) + "/Models");
    qInfo("PASS profiles move, copy and keep each edition apart");
    return 0;
}
