#include "Updates.h"
#include "CrashedJob.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QProcess>
#include <QSettings>
#include <QSysInfo>
#include <QTemporaryDir>
#include <cstring>

#define CHECK(condition) do { if (!(condition)) { qCritical("Failed at %d: %s", __LINE__, #condition); return 1; } } while (0)

static const QByteArray package("test package");
static QJsonObject row(QString version, QByteArray content = package) {
    const auto digest = QCryptographicHash::hash(content, QCryptographicHash::Sha256).toHex();
    QtRelease release;
    release.version = version;
    QJsonObject asset{{"name", release.filename()}, {"size", content.size()}, {"state", "uploaded"},
                      {"digest", "sha256:" + QString::fromLatin1(digest)},
                      {"browser_download_url", "https://example.org/ignored"}};
    return {{"tag_name", "v" + version}, {"draft", false}, {"prerelease", version.contains('-')},
            {"published_at", "2027-01-02T03:04:05Z"}, {"body", "- Change\r\n\r\n### Install\r\n\r\nRun it."},
            {"assets", QJsonArray{asset}}};
}

class Response : public QNetworkReply {
    QByteArray body;
public:
    Response(const QNetworkRequest &request, QByteArray data, bool more, QObject *parent)
        : QNetworkReply(parent), body(data) {
        setRequest(request);
        setUrl(request.url());
        setAttribute(QNetworkRequest::HttpStatusCodeAttribute, body.isNull() ? 503 : 200);
        if (more) setRawHeader("Link", "<https://example.org/ignored>; rel=\"next\"");
        open(QIODevice::ReadOnly);
        QTimer::singleShot(0, this, [this] {
            if (isFinished()) return;
            emit readyRead();
            setFinished(true);
            emit finished();
        });
    }
    void abort() override { setFinished(true); }
    qint64 readData(char *out, qint64 limit) override {
        if (body.isEmpty()) return -1;
        auto count = qMin<qint64>(limit, body.size());
        std::memcpy(out, body.data(), count);
        body.remove(0, count);
        return count;
    }
};

class Network : public QNetworkAccessManager {
public:
    QList<QByteArray> pages;
    QList<QUrl> requests;
    QByteArray payload = package;
    QNetworkReply *createRequest(Operation, const QNetworkRequest &req, QIODevice *) override {
        requests << req.url();
        const bool listing = req.url().host() == "api.github.com";
        auto data = listing ? (pages.isEmpty() ? QByteArray("[]") : pages.takeFirst()) : payload;
        return new Response(req, data, listing && !pages.isEmpty(), this);
    }
};

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    app.setOrganizationName("PlayerUpdateTests");
    app.setApplicationName("PlayerUpdateTests");
    QTemporaryDir settings;
    CHECK(settings.isValid());
    const bool crashes = willCrash();
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    if (app.arguments().contains("--live")) {
        QNetworkAccessManager github;
        Updates live(github, false);
        QObject::connect(&live, &Updates::changed, &app, [&] {
            if (live.phase() == "checking") return;
            qInfo().noquote() << live.status();
            app.exit(live.phase() == "current" || live.phase() == "available" ? 0 : 1);
        });
        QTimer::singleShot(45000, &app, [&] { app.exit(2); });
        return app.exec();
    }
    CHECK(QtRelease::newer("1.10.0", "1.9.12"));
    CHECK(QtRelease::newer("1.2.0-beta.10", "1.2.0-beta.9"));
    CHECK(QtRelease::newer("1.2.0", "1.2.0-beta.11"));
    CHECK(!QtRelease::newer("1.2.0-beta.12", "1.2.0"));
    CHECK(!QtRelease::newer("1.2.0", "1.2.0"));
    CHECK(!QtRelease::newer("1.2.0/other", "0.1.0"));
    CHECK(QtRelease::newer("1.0.0-rc.1", "1.0.0-beta.999"));
    CHECK(QtRelease::newer("1.0.0-rc.10", "1.0.0-rc.9"));
    CHECK(QtRelease::newer("1.0.0", "1.0.0-rc.10"));
    CHECK(!QtRelease::newer("1.0.0-rc.2", "1.0.0"));
    for (const auto *bad : {"1.0.0-rc.0", "1.0.0-rc.01", "1.0.0-rc", "1.0.0-rc.1/other"})
        CHECK(!QtRelease::newer(bad, "0.4.0"));
    // Previews and finals share the v tag; the prerelease flag must match the version.
    auto mislabeled = row("1.0.0-rc.4");
    mislabeled["prerelease"] = false;
    const auto rcPage = QJsonDocument(QJsonArray{row("1.0.0-rc.2"), mislabeled, row("1.0.0-rc.3")}).toJson();
    QtRelease finalOnly, candidate;
    CHECK(finalOnly.consider(rcPage, false, "0.4.0") && finalOnly.version.isEmpty());
    CHECK(candidate.consider(rcPage, true, "1.0.0-rc.1") && candidate.version == "1.0.0-rc.3");
    CHECK(candidate.url().path().contains("/v1.0.0-rc.3/Player-1.0.0-rc.3-"));
    // Releases from before the rename never match: qt-v tags and Player-Qt assets.
    auto oldTag = row("2.0.0"); oldTag["tag_name"] = "qt-v2.0.0";
    auto oldAsset = row("2.0.0");
    auto oldAssets = oldAsset["assets"].toArray();
    auto qtNamed = oldAssets.first().toObject();
    qtNamed["name"] = qtNamed["name"].toString().replace("Player-", "Player-Qt-");
    oldAsset["assets"] = QJsonArray{qtNamed};
    QtRelease renamed;
    CHECK(renamed.consider(QJsonDocument(QJsonArray{oldTag, oldAsset}).toJson(), true, "1.0.0") && renamed.version.isEmpty());
    auto draft = row("40.0.0"); draft["draft"] = true;
    auto mismatched = row("60.0.0"); mismatched["prerelease"] = true;
    auto foreign = row("70.0.0"); foreign["assets"] = row("80.0.0")["assets"];
    const auto first = QJsonDocument(QJsonArray{draft, mismatched, foreign, row("3.0.0-beta.2")}).toJson();
    const auto second = QJsonDocument(QJsonArray{row("2.0.0"), row("1.0.0")}).toJson();
    QtRelease stable;
    CHECK(stable.consider(first, false, "0.1.0") && stable.version.isEmpty());
    CHECK(stable.consider(second, false, "0.1.0") && stable.version == "2.0.0");
    CHECK(!stable.consider("{}", false, "0.1.0"));
    CHECK(stable.url().toString() == "https://github.com/406labs/player/releases/download/v2.0.0/" + stable.filename());
    CHECK(stable.filename().startsWith("Player-2.0.0-"));
    // Even a successful check just before quitting the old version can't delay launch.
    QSettings().setValue("updates/lastCheck", QDateTime::currentSecsSinceEpoch());
    Network network;
    Updates updates(network, false);
    QList<bool> checking;
    QObject::connect(&updates, &Updates::changed, &app, [&] { checking << updates.checking(); });
    auto await = [&](QString phase) {
        QElapsedTimer timer;
        timer.start();
        while (updates.phase() != phase && timer.elapsed() < 1000) QCoreApplication::processEvents();
        return updates.phase() == phase;
    };
    auto *timer = updates.findChild<QTimer *>();
    const auto hourly = [&] { return timer->isActive() && timer->interval() == 3600000; };
    CHECK(timer && await("current") && network.requests.size() == 1 && hourly());
    CHECK(checking == QList<bool>({true, false}));
    // Fire the actual timer early to simulate the next hour.
    const auto nextHour = [&](const QByteArray &page) {
        checking.clear();
        const auto count = network.requests.size();
        network.pages = {page};
        timer->start(0);
        QElapsedTimer wait;
        wait.start();
        while (!hourly() && wait.elapsed() < 1000) QCoreApplication::processEvents();
        return hourly() && network.requests.size() == count + 1 && checking == QList<bool>({true, false});
    };
    CHECK(nextHour({}) && updates.phase() == "error");
    CHECK(!updates.takeAnnouncement());
    CHECK(nextHour(second) && updates.phase() == "available" && updates.available() == "2.0.0");
    CHECK(updates.takeAnnouncement());
    CHECK(nextHour({}) && updates.phase() == "available" && updates.available() == "2.0.0");
    CHECK(!updates.takeAnnouncement());
    CHECK(nextHour(QJsonDocument(QJsonArray{row("2.1.0")}).toJson()) && updates.available() == "2.1.0");
    CHECK(updates.takeAnnouncement());
    CHECK(nextHour(second) && !updates.takeAnnouncement());
    // The next launch announces the same version again.
    {
        Network relaunchNetwork;
        relaunchNetwork.pages = {second};
        Updates relaunched(relaunchNetwork, false);
        QElapsedTimer wait;
        wait.start();
        while (relaunched.phase() != "available" && wait.elapsed() < 1000) QCoreApplication::processEvents();
        CHECK(relaunched.available() == "2.0.0" && relaunched.takeAnnouncement() && !relaunched.takeAnnouncement());
    }
    updates.cancel();
    CHECK(hourly());
    network.requests.clear();
    network.pages = {first, second};
    updates.setBeta(true);
    if (network.requests.isEmpty()) updates.check();
    updates.check();
    CHECK(updates.checking());
    CHECK(await("available") && updates.available() == "3.0.0-beta.2");
    CHECK(!updates.checking());
    CHECK(network.requests.size() == 2 && network.requests.last().host() == "api.github.com");
    // The notes cover every version the update brings, in the order people read them.
    const auto offered = updates.notes();
    CHECK(offered.size() == 2 && offered[0].toMap()["version"] == "3.0.0-beta.2" && offered[1].toMap()["version"] == "2.0.0");
    CHECK(offered[1].toMap()["blocks"].toList().size() == 1);
    // Starting a download during a refresh keeps the version the user chose.
    network.pages = {second};
    QObject::connect(timer, &QTimer::timeout, &updates, &Updates::downloadUpdate, Qt::SingleShotConnection);
    timer->start(0);
    CHECK(await("ready") && !updates.checking() && updates.progress() == 1 && updates.notes().size() == 2);
    CHECK(!updates.takeAnnouncement());
    CHECK(!timer->isActive() && updates.available() == "3.0.0-beta.2");
    CHECK(network.requests.size() == 4 && network.requests.last().host() == "github.com");
    if (crashes) CHECK(crashDuringJob());
    CHECK(removedAfterCrash(settings.filePath("crash"), "player-qt-update-"));
    updates.cancel();
    CHECK(updates.phase() == "idle" && updates.available().isEmpty() && updates.notes().isEmpty());
    updates.setAutomatic(false);
    CHECK(!QSettings().value("updates/automatic", true).toBool() && !timer->isActive());
    network.pages = {first, second};
    updates.setBeta(false);
    CHECK(await("available") && updates.available() == "2.0.0" && updates.notes().size() == 1);
    for (auto bad : {QByteArray("bad! package"), QByteArray("short"), package + "extra"}) {
        network.payload = bad;
        updates.downloadUpdate();
        CHECK(await("error") && updates.available().isEmpty());
        network.pages = {second};
        updates.check();
        CHECK(await("available"));
    }
    // The installer still works in this folder after Player has quit, so the next start mustn't remove it.
    network.payload = package;
    JobFolder::notes = settings.filePath("notes");
    const QDir notes(JobFolder::notes);
    bool forgotten = false;
    QObject::connect(&updates, &Updates::changed, &app, [&] { if (updates.phase() == "installing") forgotten = notes.isEmpty(); });
    updates.downloadUpdate();
    CHECK(await("ready") && !notes.isEmpty());
    // This test has no installer to run.
    updates.install();
    CHECK(await("error") && forgotten);
    network.pages = {second};
    updates.check();
    CHECK(await("available"));
    updates.downloadUpdate();
    CHECK(!notes.isEmpty());
    updates.cancel();
    CHECK(notes.isEmpty());
    QCoreApplication::processEvents();
    CHECK(updates.phase() == "idle");
    network.pages = {QJsonDocument(QJsonArray{row("4.0.0", {})}).toJson()};
    updates.check();
    CHECK(await("error"));
    updates.check();
    CHECK(await("current") && !timer->isActive());
    updates.check();
    CHECK(updates.checking());
    updates.cancel();
    CHECK(!updates.checking() && updates.phase() == "idle");
    Updates restored(network, false);
    CHECK(!restored.beta() && !restored.automatic() && !restored.findChild<QTimer *>()->isActive());

    // Only the Windows Installer package leaves its marker beside player.exe.
    QTemporaryDir disk;
    const auto programs = disk.filePath("Local/Programs");
    const auto perUser = programs + "/Player", perMachine = disk.filePath("Program Files/Player");
    CHECK(QDir().mkpath(perUser) && QDir().mkpath(perMachine) && QDir().mkpath(disk.filePath("Local/Programs2/Player")));
    CHECK(installation(perUser, programs) == Installation::Portable);
    for (const auto &folder : {perUser, perMachine, disk.filePath("Local/Programs2/Player")}) {
        QFile marker(folder + "/" + installedMarker);
        CHECK(marker.open(QIODevice::WriteOnly));
    }
    CHECK(installation(perUser, programs) == Installation::User);
    CHECK(installation(perUser, programs.toUpper()) == Installation::User);
    CHECK(installation(perMachine, programs) == Installation::Machine);
    CHECK(installation(disk.filePath("Local/Programs2/Player"), programs) == Installation::Machine);
    CHECK(installation(perUser, {}) == Installation::Machine);

    // An installed copy updates from the package; a portable one keeps its archive.
    QtRelease portable, packaged;
    packaged.package = Installation::User;
    portable.version = packaged.version = "5.0.0";
#ifdef Q_OS_WIN
    CHECK(packaged.filename() == "Player-5.0.0-Windows-" + QSysInfo::buildCpuArchitecture() + ".msi");
    CHECK(portable.filename() == "Player-5.0.0-Windows-" + QSysInfo::buildCpuArchitecture() + ".zip");
    auto both = row("5.0.0");
    auto assets = both["assets"].toArray();
    auto msi = assets.first().toObject();
    msi["name"] = packaged.filename();
    msi["digest"] = "sha256:" + QString(64, 'a');
    assets.append(msi);
    both["assets"] = assets;
    const auto page = QJsonDocument(QJsonArray{both}).toJson();
    QtRelease fromZip, fromPackage;
    fromPackage.package = Installation::User;
    CHECK(fromZip.consider(page, false, "4.0.0") && fromZip.filename().endsWith(".zip"));
    CHECK(fromPackage.consider(page, false, "4.0.0") && fromPackage.version == "5.0.0" && fromPackage.package == Installation::User);
    CHECK(fromPackage.filename().endsWith(".msi") && fromPackage.digest == QByteArray(32, char(0xaa)));
    CHECK(fromZip.digest != fromPackage.digest);
    // A release without a package is not offered to an installed copy.
    QtRelease missing;
    missing.package = Installation::User;
    CHECK(missing.consider(QJsonDocument(QJsonArray{row("5.0.0")}).toJson(), false, "4.0.0") && missing.version.isEmpty());
#else
    CHECK(packaged.filename() == portable.filename() && portable.filename().startsWith("Player-5.0.0-"));
#endif
#ifdef Q_OS_LINUX
    // An AppImage updates with the next AppImage, never the DEB beside it in the release.
    QtRelease image;
    image.package = Installation::AppImage;
    image.version = "5.0.0";
    CHECK(image.filename() == "Player-5.0.0-Linux-" + QSysInfo::buildCpuArchitecture() + ".AppImage");
    auto linuxRow = row("5.0.0");
    QtRelease fromDeb, fromImage, unpublished;
    fromImage.package = unpublished.package = Installation::AppImage;
    CHECK(unpublished.consider(QJsonDocument(QJsonArray{linuxRow}).toJson(), false, "4.0.0") && unpublished.version.isEmpty());
    auto linuxAssets = linuxRow["assets"].toArray();
    auto imageAsset = linuxAssets.first().toObject();
    imageAsset["name"] = image.filename();
    imageAsset["digest"] = "sha256:" + QString(64, 'a');
    linuxAssets.append(imageAsset);
    linuxRow["assets"] = linuxAssets;
    const auto linuxPage = QJsonDocument(QJsonArray{linuxRow}).toJson();
    CHECK(fromDeb.consider(linuxPage, false, "4.0.0") && fromDeb.version == "5.0.0" && fromDeb.filename().endsWith(".deb"));
    CHECK(fromImage.consider(linuxPage, false, "4.0.0") && fromImage.version == "5.0.0" && fromImage.filename().endsWith(".AppImage"));
    CHECK(fromImage.digest == QByteArray(32, char(0xaa)) && fromDeb.digest.size() == 32 && fromDeb.digest != fromImage.digest);

    // Only a copy running from inside the mount is the AppImage.
    const auto file = disk.filePath("Player.AppImage"), mounted = disk.filePath("mount/usr/bin");
    CHECK(QFile(file).open(QIODevice::WriteOnly) && QDir().mkpath(mounted));
    CHECK(appImageFile(mounted).isEmpty());
    qputenv("APPIMAGE", QFile::encodeName(file));
    qputenv("APPDIR", QFile::encodeName(disk.filePath("mount")));
    CHECK(appImageFile(mounted) == QFileInfo(file).canonicalFilePath());
    CHECK(currentInstallation(mounted) == Installation::AppImage);
    CHECK(appImageFile(perUser).isEmpty() && appImageFile(disk.filePath("mount2/usr/bin")).isEmpty());
    CHECK(QFile::remove(file) && appImageFile(mounted).isEmpty());
    CHECK(!appImageUnpacked());
    qputenv("APPDIR", "/tmp/appimage_extracted_0123");
    CHECK(appImageUnpacked());

    // The replacement script. A shell script stands in for each AppImage.
    QFile replace(app.arguments().at(1));
    CHECK(replace.open(QIODevice::ReadOnly));
    const auto commands = QString::fromUtf8(replace.readAll());
    const auto folder = disk.filePath("a \\ folder"), live = folder + "/Player.AppImage", next = folder + "/next";
    const auto put = [](const QString &path, const QByteArray &data) {
        QFile file(path);
        return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(data) == data.size();
    };
    const auto get = [](const QString &path) {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    };
    const QByteArray works = "#!/bin/sh\necho PlayerQt 5.0.0\n";
    const auto run = [&](const QByteArray &candidate, const QString &stamp) {
        if (!put(next, candidate)) return -1;
        const auto sha = QString::fromLatin1(QCryptographicHash::hash(candidate, QCryptographicHash::Sha256).toHex());
        return QProcess::execute("/bin/sh", {"-c", commands, "player-update", live, next, sha, "4.0.0", "5.0.0", "arm64", stamp});
    };
    CHECK(QDir().mkpath(folder) && put(live, "running"));
    const auto stamp = fileStamp(live);
    CHECK(run(works + "exit 42\n", stamp) > 0 && get(live) == "running");
    CHECK(run("#!/bin/sh\necho PlayerQt 4.9.0\n", stamp) > 0 && get(live) == "running");
    CHECK(put(live, "another file") && run(works, stamp) > 0 && get(live) == "another file");
    CHECK(QFile::remove(live) && run(works, stamp) > 0 && !QFileInfo::exists(live));
    CHECK(QDir().mkpath(live) && run(works, fileStamp(live)) > 0 && QDir(live).isEmpty() && QDir().rmdir(live));
    CHECK(put(live, "running") && run(works, fileStamp(live)) == 0 && get(live) == works && !QFileInfo::exists(next));
#endif
    return 0;
}
