#include "TranscriptionModels.h"
#include "CrashedJob.h"
#include "OtherPrograms.h"
#include "TestWait.h"
#include <QCoreApplication>
#include <QDir>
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
    QByteArray body, answer;
    QTcpSocket *waiting = nullptr;
    const auto send = [&](QTcpSocket *client) {
        client->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: "
                      + QByteArray::number(body.size()) + "\r\n\r\n" + body);
        client->disconnectFromHost();
    };
    QObject::connect(&server, &QTcpServer::newConnection, &app, [&] {
        auto *client = server.nextPendingConnection();
        QObject::connect(client, &QTcpSocket::readyRead, client, [&, client] {
            client->readAll();
            ++requests;
            if (!answer.isEmpty()) {
                client->write(answer);
                client->disconnectFromHost();
            } else if (!body.isEmpty()) send(client);
            else waiting = client;
        });
    });
    // Anyone may have these files. To change a model, add an entry with a new
    // id and set replacedBy on the old one. Extend this list, never edit it.
    const QHash<QString, QByteArray> released{
        {"base", "422f1ae452ade6f30a004d7e5c6a43195e4433bc370bf23fac9cc591f01a8898"},
        {"small", "ae85e4a935d7a567bd102fe55afc16bb595bdb618e11b2fc7591bc08120411bb"},
        {"turbo", "394221709cd5ad1f40c46e6031ca61bce88931e6e088c188294c6d5a55ffa7e2"},
        {"large-q5", "d75795ecff3f83b5faa89d1900604ad8c780abd5739fae406de19f23ecd98ad1"},
        {"large", "64d182b440b98d5203c4f9bd541544d84c605196c4f7b845dfa11fb23594d1e2"},
        {"silero", "2aa269b785eeb53a82983a20501ddf7c1d9c48e33ab63a41391ac6c9f7fb6987"},
        {"index", "044b313d29342bd3b2c77cbb64023ca0d209bd9b3247763f9d162767ef2d746a"},
        {"detector", "71bae6a857dae97eb4dcbfec528ac280f9597313de73a274418e63efd112cca3"}};
    int entries = 0;
    for (const auto &offered : {ModelCatalog::speech(), ModelCatalog::translation(), ModelCatalog::languages()}) {
        const auto *recommended = offered.find(offered.recommended), *faster = offered.find(offered.faster);
        CHECK(recommended && recommended->replacedBy.isEmpty() && !recommended->detector);
        CHECK(offered.faster.isEmpty() || (faster && faster->replacedBy.isEmpty() && !faster->detector));
        for (const auto &item : offered.models) {
            CHECK(released.value(item.id) == item.sha && offered.find(item.id) == &item);
            CHECK(item.bytes > 0 && offered.latest(item.id));
            // A helper checks a file of a known family. Without one, only the exact file will do.
            CHECK(!item.family.isEmpty() || item.exact);
            ++entries;
        }
    }
    CHECK(entries == released.size());
    auto catalog = ModelCatalog::speech();
    for (auto &item : catalog.models) {
        CHECK(item.url.scheme() == "https" && item.sha.size() == 64 && item.bytes > 0);
        item.url = QUrl(QString("http://127.0.0.1:%1/%2").arg(server.serverPort()).arg(item.url.fileName()));
        item.bytes = bytes.size();
        item.sha = digest;
    }
    const auto root = dir.filePath("models");
    const auto helper = app.applicationFilePath();
    const auto existing = dir.filePath("a model 带空格.bin");
    QFile file(existing);
    CHECK(file.open(QFile::WriteOnly) && file.write(bytes) == bytes.size());
    file.close();
    const auto until = [&](auto condition) { return waitUntil(condition, {}); };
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
    CHECK(models.items().first().toMap()["ready"].toBool() && !models.items().first().toMap()["variant"].toBool());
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
        revised.models.first().sha = QByteArray(64, 'f');
        revised.models.first().bytes *= 2;
        revised.models.last().sha = QByteArray(64, 'e');
        TranscriptionModels other(network, root, helper, revised);
        const auto variant = other.items().first().toMap();
        CHECK(variant["ready"].toBool() && variant["variant"].toBool());
        CHECK(variant["size"] == models.items().first().toMap()["size"]);
        // A different variant is allowed for a Whisper model, never the detector.
        CHECK(other.resolve("silero").path.isEmpty());
        other.link("silero", QUrl::fromLocalFile(wrong));
        CHECK(until([&] { return !other.busy(); }) && other.error().contains("Silero v6.2.0"));
        CHECK(models.resolve("silero").path == existing);
    }
    models.remove("silero");
    qputenv("PLAYER_TEST_MODEL_PROBE", "base");
    if (willCrash()) {
        models.download("small", false);
        CHECK(crashDuringJob());
    }
    CHECK(removedAfterCrash(dir.filePath("crash"), ".player-model-"));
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
    // Neither the stopped and failed downloads nor the finished one leave a folder behind.
    CHECK(QDir(root).entryList(QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty());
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

    // What each model takes up and who uses it. Only files in Player's own folder can be deleted.
    {
        const auto entry = [&](const QString &id) {
            for (const auto &item : models.items()) if (item.toMap()["id"] == id) return item.toMap();
            return QVariantMap{};
        };
        const auto put = [&](const QString &path) {
            QFile::remove(path);
            QFile model(path);
            return model.open(QFile::WriteOnly) && model.write(bytes) == bytes.size();
        };
        const auto link = [&](const char *id, const QString &path) {
            qputenv("PLAYER_TEST_MODEL_PROBE", id);
            models.link(id, QUrl::fromLocalFile(path));
            return until(idle) && models.resolve(id).path == path;
        };
        body = bytes;
        models.download("turbo", false);
        CHECK(until(idle) && entry("turbo")["stored"].toLongLong() == bytes.size() && entry("turbo")["erasable"].toBool());
        CHECK(entry("small")["stored"].toLongLong() == 0 && !entry("small")["housed"].toBool());
        const auto outside = dir.filePath("outside.bin"), inside = QDir(root).filePath("inside.bin");
        CHECK(put(outside) && put(inside) && link("base", outside) && link("small", inside));
        CHECK(entry("base")["stored"].toLongLong() == bytes.size() && !entry("base")["housed"].toBool() && !entry("base")["erasable"].toBool());
        CHECK(entry("small")["housed"].toBool() && entry("small")["erasable"].toBool());
        models.setPreferred("turbo");
        CHECK(entry("turbo")["used"].toBool() && entry("small")["used"].toBool() && !entry("base")["used"].toBool());
        models.setPreferred("small");
        CHECK(entry("small")["use"] == "Used by default" && entry("turbo")["use"] == "Used for Recommended");
        models.setPreferred("turbo");
        CHECK(entry("turbo")["use"] == "Used by default" && entry("small")["use"] == "Used for Faster" && entry("base")["use"] == "Not used");
        // Another entry linked to the same file doesn't count it twice, or delete it.
        const auto shared = models.resolve("turbo").path;
        CHECK(link("base", shared) && !entry("base")["housed"].toBool() && entry("turbo")["housed"].toBool());
        models.erase("base");
        CHECK(QFile::exists(shared) && link("base", outside));
        models.reserve({"turbo"});
        models.erase("turbo");
        models.remove("turbo");
        CHECK(QFile::exists(shared) && entry("turbo")["inUse"].toBool());
        models.reserve({});
        CHECK(!entry("turbo")["inUse"].toBool() && !entry("turbo")["variant"].toBool());
        models.erase("base");
        CHECK(QFile::exists(outside) && models.resolve("base").path == outside && !models.error().isEmpty());
        models.remove("base");
        CHECK(QFile::exists(outside) && models.resolve("base").path.isEmpty() && models.error().isEmpty());
        models.setInUse("small", false);
        models.erase("small");
        CHECK(QFile::exists(inside) && !models.resolve("small").path.isEmpty());
        models.setInUse({}, false);
        // A file that changed since it was checked might be something else.
        QFile changed(inside);
        CHECK(changed.open(QFile::Append) && changed.write("!") == 1);
        changed.close();
        CHECK(!entry("small")["erasable"].toBool());
        models.erase("small");
        CHECK(QFile::exists(inside));
        CHECK(put(inside) && link("small", inside));
        models.erase("small");
        CHECK(!QFile::exists(inside) && models.resolve("small").path.isEmpty() && models.error().isEmpty());
#ifndef Q_OS_WIN
        CHECK(QFile::link(outside, inside) && link("small", inside) && !entry("small")["erasable"].toBool());
        models.erase("small");
        CHECK(QFile::exists(outside) && QFile::exists(inside));
        models.remove("small");
        CHECK(QFile::remove(inside));
#endif
        const auto downloaded = models.resolve("turbo").path;
        models.erase("turbo");
        CHECK(!downloaded.isEmpty() && !QFile::exists(downloaded) && models.resolve("turbo").path.isEmpty());
        models.setPreferred("base");
    }

    auto translation = ModelCatalog::translation();
    auto &index = translation.models.first();
    CHECK(index.id == "index" && index.url.host() == "huggingface.co" && index.url.path().endsWith(".gguf"));
    index.url = QUrl(QString("http://127.0.0.1:%1/index.gguf").arg(server.serverPort()));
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

    // A download gets its name although another program opens every new file.
    {
        const auto watched = dir.filePath("models/Watched");
        TranscriptionModels downloader(network, watched, helper, translation);
        FileScanner scanner(watched);
        waiting = nullptr;
        body.clear();
        downloader.download("index", false);
        CHECK(until([&] { return waiting && scanner.tries > 0; }));
        body = bytes;
        send(waiting);
        CHECK(until([&] { return !downloader.busy(); }) && downloader.error().isEmpty() && !downloader.resolve("index").path.isEmpty());
    }

    // An app update recommends a new model.
    const auto entry = [&](const QString &id, const QString &replacedBy = {}) {
        ModelCatalog::Model model{id, id.toUpper(), {}, catalog.models.first().url, bytes.size(), digest, id};
        model.replacedBy = replacedBy;
        return model;
    };
    const ModelCatalog before1{"versions", {entry("one"), entry("quick")}, "one", "quick"};
    const ModelCatalog after{"versions", {entry("three"), entry("one", "two"), entry("two", "three"), entry("quick")},
                             "three", "quick"};
    const auto shown = [](const TranscriptionModels &manager) {
        QStringList ids;
        for (const auto &item : manager.items()) ids << item.toMap()["id"].toString();
        return ids.join(' ');
    };
    const auto offer = [](const TranscriptionModels &manager, const QString &id) {
        for (const auto &item : manager.items())
            if (item.toMap()["id"] == id) return item.toMap()["update"].toMap()["name"].toString();
        return QString();
    };
    const auto versions = dir.filePath("models/Versions");
    {
        TranscriptionModels fresh(network, versions, helper, after);
        CHECK(fresh.preferred() == "three" && shown(fresh) == "three quick" && offer(fresh, "three").isEmpty());
    }
    {
        TranscriptionModels old(network, versions, helper, before1);
        old.download("one", false);
        CHECK(until([&] { return !old.busy(); }) && !old.resolve("one").path.isEmpty());
    }
    {
        TranscriptionModels updated(network, versions, helper, after);
        const auto done = [&] { return !updated.busy(); };
        int switched = 0;
        QObject::connect(&updated, &TranscriptionModels::preferredChanged, &app, [&] { ++switched; });
        const auto kept = updated.resolve("one").path;
        // The old model keeps working and stands in for the new one.
        CHECK(updated.preferred() == "one" && QFileInfo::exists(kept) && shown(updated) == "one quick");
        CHECK(offer(updated, "one") == "THREE" && offer(updated, "quick").isEmpty());
        CHECK(updated.items().first().toMap()["role"] == "Recommended");
        // Advice names only models the list shows.
        CHECK(updated.supporting("yue") == QStringList({"ONE", "QUICK"}));
        CHECK(updated.missing("one", false).value("bytes").toLongLong() == 0);
        updated.setInUse("one", false);
        updated.update("one");
        CHECK(done());
        updated.setInUse({}, false);
        updated.update("quick");
        updated.update("three");
        CHECK(done());
        body = bytes.left(3);
        updated.update("one");
        CHECK(until(done) && updated.errorId() == "one" && !updated.error().isEmpty());
        CHECK(updated.preferred() == "one" && updated.resolve("one").path == kept);
        body.clear();
        updated.update("one");
        CHECK(!done());
        updated.cancel();
        CHECK(done() && updated.preferred() == "one" && updated.resolve("one").path == kept && !switched);
        body = bytes;
        updated.update("one");
        CHECK(until(done) && updated.error().isEmpty() && updated.preferred() == "three" && switched == 1);
        CHECK(!QFileInfo::exists(kept) && shown(updated) == "three quick" && offer(updated, "three").isEmpty());
        CHECK(updated.supporting("yue") == QStringList({"THREE", "QUICK"}));
        updated.remove("three");
        CHECK(updated.preferred() == "three" && updated.resolve("three").path.isEmpty());
        // A linked file is the user's own.
        qputenv("PLAYER_TEST_MODEL_PROBE", "two");
        updated.link("one", QUrl::fromLocalFile(wrong));
        CHECK(until(done) && updated.errorId() == "one" && updated.preferred() == "three");
        qputenv("PLAYER_TEST_MODEL_PROBE", "one");
        updated.link("one", QUrl::fromLocalFile(wrong));
        CHECK(until(done) && updated.error().isEmpty() && updated.preferred() == "one");
        updated.remove("one");
        CHECK(updated.preferred() == "three" && QFileInfo::exists(wrong));
        qputenv("PLAYER_TEST_MODEL_PROBE", "quick");
        updated.link("quick", QUrl::fromLocalFile(wrong));
        CHECK(until(done) && updated.resolve("quick").path == wrong);
        updated.setPreferred("quick");
        CHECK(QSettings().value("versions/choice") == "faster" && updated.preferred() == "quick");
    }
    {
        // A specific old model linked by the user, and picked by name.
        QSettings prefs;
        const auto stamp = QString::number(QFileInfo(wrong).size()) + ":" +
                           QString::number(QFileInfo(wrong).lastModified().toMSecsSinceEpoch());
        prefs.setValue("versions/models/two/link", wrong);
        prefs.setValue("versions/models/two/stamp", stamp);
        prefs.setValue("versions/models/two/digest", digest);
        TranscriptionModels updated(network, versions, helper, after);
        const auto done = [&] { return !updated.busy(); };
        updated.setPreferred("two");
        CHECK(prefs.value("versions/choice") == "recommended" && updated.preferred() == "two" && offer(updated, "two") == "THREE");
        updated.update("two");
        CHECK(until(done) && updated.preferred() == "three" && QFileInfo::exists(wrong));
        CHECK(shown(updated) == "three two quick" && offer(updated, "two").isEmpty());
        updated.setPreferred("two");
        CHECK(prefs.value("versions/choice") == "two" && updated.preferred() == "two");
        updated.remove("two");
        CHECK(updated.preferred() == "three" && QFileInfo::exists(wrong) && shown(updated) == "three quick");
    }
    {
        // A usable file wins over one that's missing, whichever is newer.
        QSettings prefs;
        prefs.remove("versions");
        const auto link = [&](const QString &id, const QString &path) {
            const QFileInfo info(wrong);
            prefs.setValue("versions/models/" + id + "/link", path);
            prefs.setValue("versions/models/" + id + "/digest", digest);
            prefs.setValue("versions/models/" + id + "/stamp", QString::number(info.size()) + ":" +
                           QString::number(info.lastModified().toMSecsSinceEpoch()));
        };
        TranscriptionModels updated(network, versions, helper, after);
        link("one", dir.filePath("away.bin"));
        CHECK(updated.preferred() == "one" && shown(updated) == "one quick");
        link("two", wrong);
        CHECK(updated.preferred() == "two" && shown(updated) == "one two quick");
        link("three", dir.filePath("away.bin"));
        CHECK(updated.preferred() == "two" && shown(updated) == "three one two quick");
        // Picked by name, the missing one can be repaired.
        updated.setPreferred("three");
        CHECK(updated.preferred() == "three" && updated.resolve("three").path.isEmpty());
        link("three", wrong);
        CHECK(updated.preferred() == "three");
    }
    {
        // Someone put their own file where Player's download was.
        QSettings().remove("versions");
        QDir(versions).removeRecursively();
        TranscriptionModels old(network, versions, helper, before1);
        old.download("one", false);
        CHECK(until([&] { return !old.busy(); }));
        const auto replaced = old.resolve("one").path;
        QFile own(replaced);
        CHECK(!replaced.isEmpty() && own.open(QFile::WriteOnly) && own.write("my own weights") == 14);
        own.close();
        TranscriptionModels updated(network, versions, helper, after);
        updated.update("one");
        CHECK(until([&] { return !updated.busy(); }) && updated.preferred() == "three" && shown(updated) == "three one quick");
        CHECK(own.open(QFile::ReadOnly) && own.readAll() == "my own weights");
    }
    // The model saved before choices had names.
    for (const auto &[saved, choice] : {std::pair{"turbo", "turbo"}, {"small", "small"}, {"base", "base"}, {"gone", "turbo"}}) {
        QSettings().remove("transcription");
        QSettings().setValue("transcription/preferred", saved);
        CHECK(TranscriptionModels(network, root, helper).preferred() == choice);
    }
    QSettings().setValue("transcription/preferred", "turbo");
    CHECK(TranscriptionModels(network, root, helper).items().at(2).toMap()["role"] == "Recommended");

    // The language detector comes from the release this version belongs to. No helper checks it.
    auto languages = ModelCatalog::languages();
    CHECK(languages.models.size() == 1 && languages.models[0].url.toString().startsWith("https://github.com/406labs/player/releases/download/v"));
    CHECK(languages.models[0].url.fileName() == "player-languages.tar");
    languages.models[0].url = QUrl(QString("http://127.0.0.1:%1/player-languages.tar").arg(server.serverPort()));
    languages.models[0].bytes = bytes.size();
    languages.models[0].sha = digest;
    TranscriptionModels detectors(network, dir.filePath("languages"), "/no/helper", languages);
    const auto settled = [&] { return !detectors.busy(); };
    const auto first = [&] { return detectors.items().first().toMap(); };
    CHECK(first()["suffix"] == "tar");
    // The question before a download names where it comes from.
    const auto host = [&](const ModelCatalog &catalog) { return TranscriptionModels(network, root, helper, catalog).items().first().toMap()["host"]; };
    CHECK(host(ModelCatalog::languages()) == "GitHub" && host(ModelCatalog::speech()) == "Hugging Face");
    const auto stranger = dir.filePath("other.tar"), genuine = dir.filePath("player-languages.tar");
    QFile other(stranger);
    CHECK(other.open(QFile::WriteOnly) && other.write(QByteArray(bytes.size(), 'a')) == bytes.size());
    other.close();
    detectors.link("detector", QUrl::fromLocalFile(stranger));
    CHECK(until(settled) && detectors.error().contains("player-languages.tar") && detectors.resolve("detector").path.isEmpty());
    QFile published(genuine);
    CHECK(published.open(QFile::WriteOnly) && published.write(bytes) == bytes.size());
    published.close();
    detectors.link("detector", QUrl::fromLocalFile(genuine));
    CHECK(until(settled) && detectors.error().isEmpty() && detectors.resolve("detector").path == genuine);
    detectors.remove("detector");
    CHECK(detectors.resolve("detector").path.isEmpty() && QFileInfo::exists(genuine));
    // A version that isn't published yet has no file to download.
    answer = "HTTP/1.1 404 Not Found\r\nConnection: close\r\nContent-Length: 0\r\n\r\n";
    detectors.download("detector", false);
    CHECK(until(settled) && detectors.error().contains("isn’t available for this version") && detectors.resolve("detector").path.isEmpty());
    // Settings has the button for a file someone already has; a form says where to find it.
    CHECK(detectors.error().endsWith("choose “Already downloaded?”.") && detectors.formError().endsWith("in Settings → Subtitles."));
    answer.clear();
    // Offline, Player says so and that's all.
    {
        auto unreachable = languages;
        QTcpServer closed;
        CHECK(closed.listen(QHostAddress::LocalHost, 0));
        unreachable.models[0].url.setPort(closed.serverPort());
        closed.close();
        TranscriptionModels offline(network, dir.filePath("languages"), {}, unreachable);
        offline.download("detector", false);
        CHECK(until([&] { return !offline.busy(); }) && offline.error().contains("connection") && offline.resolve("detector").path.isEmpty());
        CHECK(QDir(dir.filePath("languages")).entryList(QDir::Files | QDir::Hidden).isEmpty());
    }
    // A newer or damaged file doesn't get in, however it's named.
    body = QByteArray(bytes.size(), 'b');
    detectors.download("detector", false);
    CHECK(until(settled) && !detectors.error().isEmpty() && detectors.resolve("detector").path.isEmpty());
    body = bytes;
    detectors.download("detector", false);
    CHECK(until(settled) && detectors.error().isEmpty() && detectors.resolve("detector").sha == digest);
    detectors.remove("detector");
    CHECK(QDir(dir.filePath("languages")).entryList(QDir::Files).isEmpty());
    return 0;
}
