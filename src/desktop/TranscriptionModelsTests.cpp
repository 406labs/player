#include "TranscriptionModels.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QSettings>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>

#define CHECK(test) do { if (!(test)) { qCritical("Failure at %d: %s", __LINE__, #test); return 1; } } while (0)

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const QByteArray bytes("test weights");
    const auto digest = QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex();
    const auto family = qgetenv("PLAYER_TEST_MODEL_PROBE");
    if (!family.isEmpty()) {
        QFile input;
        CHECK(input.open(stdin, QFile::ReadOnly));
        input.readAll();
        std::printf("{\"event\":\"ready\",\"backend\":\"cpu\",\"family\":\"%s\"}\n"
                    "{\"event\":\"done\",\"digest\":\"%s\"}\n", family.constData(), digest.constData());
        return 0;
    }
    QTemporaryDir dir;
    CHECK(dir.isValid());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path());
    QCoreApplication::setOrganizationName("test");
    qputenv("PLAYER_TEST_MODEL_PROBE", "base");
    QNetworkAccessManager network;
    QTcpServer server;
    CHECK(server.listen(QHostAddress::LocalHost, 0));
    int requests = 0;
    QByteArray body;
    QObject::connect(&server, &QTcpServer::newConnection, &app, [&] {
        auto *client = server.nextPendingConnection();
        QObject::connect(client, &QTcpSocket::readyRead, client, [&, client] {
            client->readAll();
            ++requests;
            if (!body.isEmpty()) {
                client->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: "
                              + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                client->disconnectFromHost();
            }
        });
    });
    auto catalog = TranscriptionModels::catalog();
    CHECK(catalog.size() == 5);
    for (auto &item : catalog) {
        CHECK(item.url.scheme() == "https" && item.sha.size() == 64 && item.bytes > 0);
        item.url = QUrl(QString("http://127.0.0.1:%1/model").arg(server.serverPort()));
        item.bytes = bytes.size();
        item.sha = digest;
    }
    const auto root = dir.filePath("models");
    const auto helper = app.applicationFilePath();
    const auto existing = dir.filePath("a model 带空格.bin");
    QFile file(existing);
    CHECK(file.open(QFile::WriteOnly) && file.write(bytes) == bytes.size());
    file.close();
    auto until = [&](auto condition) {
        QElapsedTimer clock;
        clock.start();
        while (!condition() && clock.elapsed() < 5000) app.processEvents(QEventLoop::AllEvents, 10);
        return condition();
    };
    {
        TranscriptionModels models(network, root, helper, catalog);
        CHECK(models.preferred() == "turbo");
        CHECK(models.missing("base", false).value("bytes").toLongLong() == bytes.size());
        CHECK(models.missing("base", true).value("bytes").toLongLong() == bytes.size() * 2);
        CHECK(!models.busy() && requests == 0);
        models.link("base", QUrl::fromLocalFile(existing));
        CHECK(until([&] { return !models.busy(); }));
        CHECK(models.resolve("base").path == existing && models.resolve("base").sha == digest);
        models.setPreferred("base");
        CHECK(requests == 0);
    }
    TranscriptionModels models(network, root, helper, catalog);
    CHECK(models.preferred() == "base" && models.resolve("base").path == existing);

    const auto idle = [&] { return !models.busy(); };
    CHECK(models.items().first().toMap()["availability"].toString().contains("Matches Player"));
    // A wrong selection must leave the existing working model in place.
    const auto wrong = dir.filePath("ggml-base-q5_1.bin");
    CHECK(file.copy(wrong));
    qputenv("PLAYER_TEST_MODEL_PROBE", "small");
    models.link("base", QUrl::fromLocalFile(wrong));
    CHECK(until(idle) && models.errorId() == "base" && models.error().contains("Small Q5") &&
          models.error().contains("Base Q5") && models.resolve("base").path == existing);
    qputenv("PLAYER_TEST_MODEL_PROBE", "silero");
    models.link("silero", QUrl::fromLocalFile(existing));
    CHECK(until(idle) && models.resolve("silero").path == existing);
    {
        auto revised = catalog;
        revised.first().sha = QByteArray(64, 'f');
        revised.first().bytes *= 2;
        revised.last().sha = QByteArray(64, 'e');
        TranscriptionModels other(network, root, helper, revised);
        const auto variant = other.items().first().toMap();
        CHECK(variant["ready"].toBool() && variant["availability"].toString().contains("Compatible variant"));
        CHECK(variant["size"] == models.items().first().toMap()["size"]);
        // A different variant is allowed for a Whisper model, never the detector.
        CHECK(other.resolve("silero").path.isEmpty());
        other.link("silero", QUrl::fromLocalFile(wrong));
        CHECK(until([&] { return !other.busy(); }) && other.error().contains("Silero v6.2.0"));
        CHECK(models.resolve("silero").path == existing);
    }
    models.remove("silero");
    qputenv("PLAYER_TEST_MODEL_PROBE", "base");
    models.download("small", false);
    CHECK(until([&] { return requests > 0; }));
    models.cancel();
    CHECK(idle() && models.resolve("small").path.isEmpty());
    for (const auto &bad : {bytes.left(4), bytes + "!", QByteArray(bytes.size(), 'a')}) {
        body = bad;
        models.download("small", false);
        CHECK(until(idle) && !models.error().isEmpty() && models.resolve("small").path.isEmpty());
    }
    body = bytes;
    models.download("small", true);
    CHECK(until(idle) && models.error().isEmpty());
    const auto managed = models.resolve("small");
    CHECK(!managed.path.isEmpty() && managed.sha == digest && QFile::exists(managed.path));
    CHECK(models.missing("small", true).value("bytes").toLongLong() == 0);
    CHECK(!models.resolve("silero").path.isEmpty());
    // A replacement Player binary must find both kinds of model offline.
    {
        const int before = requests;
        TranscriptionModels reopened(network, root, helper, catalog);
        CHECK(reopened.preferred() == "base" && reopened.resolve("base").path == existing);
        CHECK(reopened.resolve("small").path == managed.path);
        CHECK(reopened.missing("small", true).value("bytes").toLongLong() == 0);
        CHECK(!reopened.busy() && requests == before);
    }
    CHECK(file.rename(existing + ".away"));
    CHECK(models.resolve("base").path.isEmpty());
    CHECK(file.rename(existing));
    CHECK(models.resolve("base").path == existing);
    models.setInUse("base", false);
    models.remove("base");
    CHECK(models.resolve("base").path == existing);
    models.setInUse({}, false);
    CHECK(file.open(QFile::Append) && file.write("!") == 1);
    file.close();
    CHECK(models.resolve("base").path.isEmpty());
    models.remove("base");
    CHECK(file.open(QFile::ReadOnly) && file.readAll() == bytes + "!");
    file.close();

    QFile damaged(managed.path);
    CHECK(damaged.open(QFile::Append) && damaged.write("!") == 1);
    damaged.close();
    CHECK(models.resolve("small").path.isEmpty());
    models.download("small", false);
    CHECK(idle() && !models.error().isEmpty() && damaged.size() == bytes.size() + 1);
    models.remove("small");
    CHECK(!QFile::exists(managed.path) && QFile::exists(existing));
    models.remove("silero");
    CHECK(models.resolve("silero").path.isEmpty());

    auto translation = TranscriptionModels::translationCatalog();
    auto &index = translation.first();
    CHECK(index.id == "index" && index.url.host() == "huggingface.co" && index.url.path().endsWith(".gguf"));
    index.url = catalog.first().url;
    index.bytes = bytes.size();
    index.sha = digest;
    const auto translationRoot = dir.filePath("models/Translation");
    TranscriptionModels translator(network, translationRoot, helper, translation);
    const auto ready = [&] { return !translator.busy(); };
    CHECK(translator.preferred() == "index" && translator.items().size() == 1);
    CHECK(translator.missing("index", false).value("ids").toStringList() == QStringList{"index"});
    const int before = requests;
    body.clear();
    translator.download("index", false);
    CHECK(until([&] { return requests > before; }));
    translator.cancel();
    CHECK(ready() && translator.resolve("index").path.isEmpty());
    body = QByteArray(bytes.size(), '!');
    translator.download("index", false);
    CHECK(until(ready) && !translator.error().isEmpty() && translator.resolve("index").path.isEmpty());
    body = bytes;
    translator.download("index", false);
    CHECK(until(ready) && translator.error().isEmpty());
    const auto path = translator.resolve("index").path;
    CHECK(path.endsWith(".gguf") && QFileInfo(path).absolutePath() == translationRoot);
    TranscriptionModels restored(network, translationRoot, helper, translation);
    CHECK(restored.resolve("index").path == path && models.preferred() == "base");
    restored.remove("index");
    CHECK(!QFileInfo::exists(path) && QFileInfo::exists(existing));
    return 0;
}
