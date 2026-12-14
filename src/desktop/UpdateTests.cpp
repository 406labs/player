#include "Updates.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QSettings>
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
    return {{"tag_name", "qt-v" + version}, {"draft", false}, {"prerelease", version.contains('-')},
            {"assets", QJsonArray{asset}}};
}

class Response : public QNetworkReply {
    QByteArray body;
public:
    Response(const QNetworkRequest &request, QByteArray data, bool more, QObject *parent)
        : QNetworkReply(parent), body(data) {
        setRequest(request);
        setUrl(request.url());
        setAttribute(QNetworkRequest::HttpStatusCodeAttribute, 200);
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
        QTimer::singleShot(0, &live, &Updates::check);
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
    auto rc = row("1.0.0-rc.2");
    rc["tag_name"] = "v1.0.0-rc.2";
    const auto qtAsset = rc["assets"].toArray().first().toObject();
    auto playerAsset = qtAsset;
    playerAsset["name"] = qtAsset["name"].toString().replace("Player-Qt-", "Player-");
    rc["assets"] = QJsonArray{qtAsset, playerAsset};
    auto mislabeled = rc;
    mislabeled["prerelease"] = false;
    const auto rcPage = QJsonDocument(QJsonArray{rc, mislabeled, row("1.0.0-rc.3")}).toJson();
    QtRelease finalOnly, candidate, installed;
    CHECK(finalOnly.consider(rcPage, false, "0.4.0") && finalOnly.version.isEmpty());
    CHECK(candidate.consider(rcPage, true, "1.0.0-rc.1") && candidate.version == "1.0.0-rc.2");
    CHECK(candidate.url().path().contains("/v1.0.0-rc.2/Player-Qt-"));
    CHECK(installed.consider(rcPage, true, "1.0.0-rc.1", true));
    CHECK(installed.filename() == playerAsset["name"].toString());
    auto stableRelease = row("1.0.0");
    stableRelease["tag_name"] = "v1.0.0";
    const auto desktop = stableRelease["assets"].toArray().first().toObject();
    auto replacement = desktop;
    replacement["name"] = desktop["name"].toString().replace("Player-Qt-", "Player-");
    stableRelease["assets"] = QJsonArray{desktop, replacement};
    const auto transition = QJsonDocument(QJsonArray{rc, stableRelease}).toJson();
    for (const auto &prior : {"0.1.0-beta.4", "1.0.0-rc.1"}) {
        for (bool beta : {false, true}) {
            QtRelease upgrade;
            CHECK(upgrade.consider(transition, beta, prior));
            CHECK(upgrade.version == "1.0.0" && upgrade.filename() == desktop["name"].toString());
        }
    }
    QtRelease inPlace;
    CHECK(inPlace.consider(transition, true, "1.0.0-rc.1", true));
    CHECK(inPlace.version == "1.0.0" && inPlace.filename() == replacement["name"].toString());
    auto draft = row("40.0.0"); draft["draft"] = true;
    auto swift = row("50.0.0"); swift["tag_name"] = "v50.0.0";
    auto swiftAsset = swift["assets"].toArray().at(0).toObject();
    swiftAsset["name"] = swiftAsset["name"].toString().replace("Player-Qt-", "Player-");
    swift["assets"] = QJsonArray{swiftAsset};
    auto shared = swift;
    shared["assets"] = QJsonArray{swiftAsset, row("50.0.0")["assets"].toArray().at(0)};
    const auto combined = QJsonDocument(QJsonArray{shared}).toJson();
    QtRelease separate, successor;
    CHECK(separate.consider(combined, false, "0.4.0") && separate.filename().startsWith("Player-Qt-"));
    CHECK(separate.url().path().contains("/v50.0.0/"));
    CHECK(successor.consider(QJsonDocument(QJsonArray{swift, row("51.0.0")}).toJson(), true, "0.4.0", true));
    CHECK(successor.version.isEmpty());
    CHECK(successor.consider(combined, false, "0.4.0", true) && successor.filename() == swiftAsset["name"].toString());
    CHECK(successor.unified && successor.playerBundle && !successor.digest.isEmpty());
    auto mismatched = row("60.0.0"); mismatched["prerelease"] = true;
    auto foreign = row("70.0.0"); foreign["assets"] = row("80.0.0")["assets"];
    const auto first = QJsonDocument(QJsonArray{draft, swift, mismatched, foreign, row("3.0.0-beta.2")}).toJson();
    const auto second = QJsonDocument(QJsonArray{row("2.0.0"), row("1.0.0")}).toJson();
    QtRelease stable;
    CHECK(stable.consider(first, false, "0.1.0") && stable.version.isEmpty());
    CHECK(stable.consider(second, false, "0.1.0") && stable.version == "2.0.0");
    CHECK(!stable.consider("{}", false, "0.1.0"));
    CHECK(stable.url().toString() == "https://github.com/406labs/player/releases/download/qt-v2.0.0/" + stable.filename());
    Network network;
    Updates updates(network, false);
    auto await = [&](QString phase) {
        QElapsedTimer timer;
        timer.start();
        while (updates.phase() != phase && timer.elapsed() < 1000) QCoreApplication::processEvents();
        return updates.phase() == phase;
    };
    network.pages = {first, second};
    updates.setBeta(true);
    if (network.requests.isEmpty()) updates.check();
    updates.check();
    CHECK(await("available") && updates.available() == "3.0.0-beta.2");
    CHECK(network.requests.size() == 2 && network.requests.last().host() == "api.github.com");
    updates.downloadUpdate();
    CHECK(await("ready") && updates.progress() == 1);
    CHECK(network.requests.last().host() == "github.com");
    updates.cancel();
    CHECK(updates.phase() == "idle" && updates.available().isEmpty());
    updates.setAutomatic(false);
    CHECK(!QSettings().value("updates/automatic", true).toBool());
    network.pages = {first, second};
    updates.setBeta(false);
    CHECK(await("available") && updates.available() == "2.0.0");
    for (auto bad : {QByteArray("bad! package"), QByteArray("short"), package + "extra"}) {
        network.payload = bad;
        updates.downloadUpdate();
        CHECK(await("error") && updates.available().isEmpty());
        network.pages = {second};
        updates.check();
        CHECK(await("available"));
    }
    updates.downloadUpdate();
    updates.cancel();
    QCoreApplication::processEvents();
    CHECK(updates.phase() == "idle");
    network.pages = {QJsonDocument(QJsonArray{row("4.0.0", {})}).toJson()};
    updates.check();
    CHECK(await("error"));
    updates.check();
    CHECK(await("current") && QSettings().contains("updates/lastCheck"));
    Updates restored(network, false);
    CHECK(!restored.beta() && !restored.automatic());
    return 0;
}
