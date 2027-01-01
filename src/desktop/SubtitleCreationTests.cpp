#include "SimulatedDetector.h"
#include "SimulatedHelper.h"
#include "SubtitleCreation.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QProcess>
#include <QSettings>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <tuple>
#include <utility>

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    if (qEnvironmentVariableIsSet("PLAYER_TEST_CREATE")) return simulate();
    QTemporaryDir dir;
    CHECK(dir.isValid());
    // Jobs keep their files in a folder of our own, so what they leave behind can be counted.
    CHECK(useTemporaryFolder(dir.filePath("temp")));
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path());
    QCoreApplication::setOrganizationName("test");
    QSettings settings;
    settings.setValue("playbackSettings/subtitleLanguage", "es");
    const auto video = dir.filePath("Episode.mkv"), english = dir.filePath("Episode.en.srt");
    CHECK(writeFile(english, "1\n00:00:00,500 --> 00:00:01,000\nHello.\n\n"));
    CHECK(QProcess::execute("ffmpeg", {"-nostdin", "-v", "error", "-f", "lavfi", "-i", "color=black:s=64x64:r=2:d=2",
        "-f", "lavfi", "-i", "aevalsrc=0.1:s=16000:d=2", "-map", "0:v", "-map", "1:a", "-c:v", "ffv1", "-c:a", "pcm_s16le", video}) == 0);

    int downloads = 0;
    QByteArray body = "test";
    // While holding, downloads wait for their last byte, so they can't finish before a check looks.
    bool holding = false;
    QList<QTcpSocket *> held;
    const auto finish = [&](QTcpSocket *client) {
        client->write(body.last(1));
        client->disconnectFromHost();
    };
    const auto release = [&] {
        holding = false;
        for (auto *client : std::exchange(held, {})) finish(client);
    };
    QTcpServer server;
    CHECK(server.listen(QHostAddress::LocalHost, 0));
    QObject::connect(&server, &QTcpServer::newConnection, &app, [&] {
        auto *client = server.nextPendingConnection();
        QObject::connect(client, &QTcpSocket::readyRead, client, [&, client] {
            client->readAll();
            ++downloads;
            if (body.isEmpty()) {
                client->write("HTTP/1.1 404 Not Found\r\nConnection: close\r\nContent-Length: 0\r\n\r\n");
                client->disconnectFromHost();
                return;
            }
            client->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body.chopped(1));
            if (holding) held.append(client);
            else finish(client);
        });
    });
    const auto local = [&](ModelCatalog catalog, const QString &suffix) {
        for (auto &model : catalog.models) {
            model.url = QUrl(QString("http://127.0.0.1:%1/%2.%3").arg(server.serverPort()).arg(model.id, suffix));
            model.bytes = 4;
            model.sha = QCryptographicHash::hash("test", QCryptographicHash::Sha256).toHex();
        }
        return catalog;
    };
    QNetworkAccessManager network;
    const auto helper = app.applicationFilePath();
    TranscriptionModels speech(network, dir.filePath("speech"), helper, local(ModelCatalog::speech(), "bin"));
    TranscriptionModels translators(network, dir.filePath("translation"), helper, local(ModelCatalog::translation(), "gguf"));

    // A player with one video.
    PlaybackRecord record;
    QVariantList audio, texts;
    std::function<void()> refresh;
    const auto attach = [&](const GeneratedSubtitle &result, bool select, const auto &done) {
        record.rememberGenerated(result);
        bool known = false;
        for (auto &entry : texts) {
            auto fields = entry.toMap();
            const bool same = fields["external"] == result.path;
            known |= same;
            if (select) fields["selected"] = same;
            entry = fields;
        }
        if (!known) {
            QVariantMap fields{{"trackId", texts.size() + 1}, {"key", "external:" + result.path}, {"external", result.path},
                {"codec", "subrip"}, {"lang", result.language}, {"title", result.title()}, {"label", result.title()},
                {"generated", true}, {"selected", select}};
            if (!result.translatedFrom.isEmpty()) fields["translationId"] = result.id;
            if (!result.parts.isEmpty()) fields["mixed"] = true;
            texts.append(fields);
        }
        refresh();
        done(true);
    };
    LocalTranscription transcription(speech, record, attach, helper, dir.filePath("transcriptions"));
    LocalTranslation translation(translators, record, attach, helper, dir.filePath("translations"));
    qint64 memory = 1LL << 40;
    SubtitleCreation creation(transcription, translation, speech, translators, [&] { return memory; });
    refresh = [&] {
        translation.setSource(video, texts);
        transcription.setSource(video, true, 2, audio);
        creation.setMedia(video, true, audio, texts);
    };
    const auto speaks = [&](const QString &lang) {
        audio = {QVariantMap{{"trackId", 1}, {"stream", 1}, {"key", "audio-" + lang}, {"lang", lang}, {"label", "Track 1"}, {"selected", true}}};
    };
    const auto text = [&](const QString &lang, bool selected = false, const QVariantMap &more = {}) {
        QVariantMap track{{"trackId", texts.size() + 1}, {"key", "text-" + QString::number(texts.size())}, {"external", english},
            {"codec", "subrip"}, {"lang", lang}, {"label", lang}, {"selected", selected}};
        track.insert(more);
        return track;
    };
    const auto shown = [&] {
        for (const auto &entry : std::as_const(texts)) if (entry.toMap()["selected"].toBool()) return entry.toMap()["title"].toString();
        return QString();
    };
    const auto until = [&](auto condition) { return waitUntil(condition, {&creation, &transcription, &translation, &speech, &translators}); };
    const auto idle = [&] { return !creation.busy(); };
    int created = 0;
    QObject::connect(&creation, &SubtitleCreation::created, &app, [&] { ++created; });

    // What Player suggests.
    CHECK(!creation.available() && !creation.issue().isEmpty() && creation.suggestion().isEmpty());
    speaks("jpn");
    refresh();
    CHECK(creation.target() == "es" && creation.source() == "audio" && creation.language() == "ja");
    CHECK(creation.plan().contains("Japanese") && creation.plan().contains("Spanish") && creation.effort().contains("two heavy jobs"));
    CHECK(creation.suggestion() == "Spanish");
    texts = {text("spa", false, {{"title", "Signs & Songs"}})};
    refresh();
    CHECK(creation.source() == "audio" && creation.suggestion() == "Spanish");
    texts = {text("ger"), text("jpn"), text("eng", true)};
    for (int i = 0; i < 3; ++i) { auto fields = texts[i].toMap(); fields["key"] = QString("text-%1").arg(i); texts[i] = fields; }
    refresh();
    CHECK(creation.source() == "text-2" && creation.language() == "en" && !creation.transcribes());
    CHECK(!creation.effort().contains("two heavy jobs") && creation.sources().size() == 4);
    auto off = texts[2].toMap();
    off["selected"] = false;
    texts[2] = off;
    refresh();
    CHECK(creation.source() == "text-1"); // The language that's spoken.
    CHECK(!creation.asksLanguage() && creation.sources()[1].toMap()["name"].toString().startsWith("German subtitles ("));
    creation.setTarget("ja");
    CHECK(creation.source() == "audio" && !creation.translates() && creation.asksLanguage());
    CHECK(creation.sources().size() == 3); // Japanese subtitles can't become Japanese ones.
    creation.setSource("text-1");
    CHECK(!creation.issue().isEmpty());
    creation.start();
    CHECK(idle() && !creation.error().isEmpty());
    creation.reset();
    CHECK(creation.target() == "es" && creation.source() == "text-1");
    texts = {text("eng", true, {{"codec", "hdmv_pgs_subtitle"}, {"external", ""}, {"stream", 3}})};
    refresh();
    CHECK(creation.source() == "audio" && creation.sources().size() == 1);
    texts = {text("spa", true)};
    refresh();
    CHECK(creation.suggestion().isEmpty());
    texts = {text("und", true)};
    refresh();
    creation.reset();
    CHECK(!creation.transcribes() && creation.asksLanguage() && creation.language() == "auto");
    texts = {text("spa", true)};
    refresh();
    creation.reset();

    // The language to create, in order of preference.
    const auto target = [&](const char *key, const QVariant &value) {
        settings.setValue(key, value);
        creation.reset();
        return creation.target();
    };
    CHECK(target("playbackSettings/subtitleLanguage", "pt-br") == "pt");
    CHECK(target("playbackSettings/subtitleLanguage", "zh-tw") == "zh");
    settings.setValue("translation/target", "fr");
    CHECK(target("playbackSettings/subtitleLanguage", "auto") == "fr" && creation.suggestion().isEmpty());
    CHECK(target("trackChoices/subtitles", QVariantMap{{"language", "ja"}}) == "ja");
    settings.remove("trackChoices/subtitles");
    CHECK(target("playbackSettings/subtitleLanguage", "es") == "es");

    // Memory.
    texts.clear();
    refresh();
    creation.refresh();
    CHECK(creation.memoryWarning().isEmpty());
    memory = 100000000;
    creation.refresh();
    CHECK(!creation.memoryWarning().isEmpty());
    creation.setTarget("ja");
    CHECK(creation.memoryWarning().contains("Faster") == (speech.find("small")->memory < speech.find("turbo")->memory));
    memory = -1;
    creation.refresh();
    CHECK(creation.memoryWarning().isEmpty());

    // Nothing is downloaded without asking, and only what's missing.
    creation.reset();
    auto needed = creation.missing()["ids"].toStringList();
    CHECK(needed == QStringList({"turbo", "index"}));
    creation.start();
    CHECK(idle() && !creation.error().isEmpty() && !downloads);
    qputenv("PLAYER_TEST_CREATE", "normal");
    body = "bad!";
    creation.start(needed);
    CHECK(creation.busy() && until(idle) && !creation.error().isEmpty() && downloads == 1 && texts.isEmpty());
    // The form has no button for a file someone already has, so it says where to find it.
    body.clear();
    creation.start(needed);
    CHECK(until(idle) && creation.error().endsWith("in Settings → Subtitles.") && texts.isEmpty());
    body = "test";
    creation.start(needed);
    speech.cancel(); // From Settings.
    CHECK(until(idle) && creation.error().isEmpty() && !created);
    creation.start(needed);
    creation.cancel();
    CHECK(idle() && !speech.busy());
    creation.start(needed);
    CHECK(until(idle) && creation.error().isEmpty() && created == 1);
    CHECK(!speech.resolve("turbo").path.isEmpty() && !translators.resolve("index").path.isEmpty());
    CHECK(texts.size() == 2 && texts[0].toMap()["title"] == "Japanese · Transcribed");
    CHECK(shown() == "Spanish · Translated from Japanese");
    CHECK(readFile(translation.resultPath()).contains("Japanese>Spanish Test."));
    CHECK(creation.missing()["ids"].toStringList().isEmpty() && creation.suggestion().isEmpty());

    CHECK(!transcription.resultPath().isEmpty() && !translation.resultPath().isEmpty());

    // The transcript is there already, so translating is all that's left.
    creation.setTarget("fr");
    CHECK(creation.source() == texts[0].toMap()["key"] && !creation.transcribes());
    CHECK(creation.sources().size() == 2); // Not the Spanish translation.
    creation.start();
    creation.subtitleChosen();
    CHECK(until(idle) && created == 2 && texts.size() == 3 && shown() == "Spanish · Translated from Japanese");
    CHECK(transcription.resultPath().isEmpty() && !translation.resultPath().isEmpty());
    creation.setTarget("ja");
    creation.setSource("audio");
    creation.start();
    CHECK(until(idle) && created == 3 && !transcription.resultPath().isEmpty() && translation.resultPath().isEmpty());
    creation.reset();

    // A model that's on disk is used before asking for another.
    CHECK(creation.model() == "turbo");
    speech.setPreferred("small");
    CHECK(speech.usable("ja") == "turbo" && speech.preferred() == "small");
    speech.setPreferred("turbo");
    creation.setSource("audio");
    creation.chooseModel("small");
    CHECK(creation.model() == "small" && creation.missing()["ids"].toStringList() == QStringList{"small"});
    creation.setLanguage("yue");
    CHECK(creation.issue().contains("Cantonese"));
    // Cantonese can be transcribed, but not translated into.
    creation.reset();
    creation.setSource("audio");
    const auto offers = [&](const QString &code) {
        for (const auto &entry : creation.targets()) if (entry.toMap()["code"] == code) return true;
        return false;
    };
    CHECK(!offers("yue"));
    creation.setLanguage("yue");
    CHECK(!creation.issue().isEmpty() && offers("yue"));
    creation.setTarget("yue");
    CHECK(creation.issue().isEmpty() && creation.transcribes());
    creation.setLanguage("ja");
    CHECK(creation.target() == "es" && creation.issue().isEmpty());
    creation.setLanguage("yue");
    creation.setTarget("yue");
    creation.setSource(texts[0].toMap()["key"].toString());
    CHECK(creation.target() == "es" && creation.issue().isEmpty());
    creation.setSource("audio");
    // Settings keeps every model, and the panel its two choices.
    speech.setPreferred("base");
    CHECK(creation.qualities().size() == 2 && creation.model() == "turbo");
    speech.setPreferred("turbo");
    creation.reset();
    speech.setExtraPass(true);
    creation.setSource("audio");
    CHECK(creation.missing()["ids"].toStringList() == QStringList{"silero"});
    speech.setExtraPass(false);

    // Cancelling the second step keeps the first.
    const auto fresh = [&](const QString &lang) {
        texts.clear();
        record = {};
        QDir(dir.filePath("transcriptions")).removeRecursively();
        speaks("und");
        refresh();
        creation.clear();
        speaks(lang);
        refresh();
        created = 0;
    };
    fresh("jpn");
    qputenv("PLAYER_TEST_CREATE", "wait-translate");
    creation.start();
    CHECK(until([&] { return creation.stage() == "Step 2 of 2" && creation.progress() > 0; }));
    CHECK(creation.status().startsWith("Step 2 of 2") && texts.size() == 1 && shown().isEmpty());
    creation.cancel();
    CHECK(idle() && creation.error().isEmpty() && !created && texts.size() == 1 && !translation.busy());
    fresh("jpn");
    qputenv("PLAYER_TEST_CREATE", "fail-translate");
    creation.start();
    CHECK(until(idle) && creation.error().contains("Japanese subtitles were kept") && !created && texts.size() == 1);
#ifdef PLAYER_GGML_VULKAN
    // The time a failed GPU attempt took doesn't count, even when it was slow to show progress, but the time
    // on the CPU does.
    fresh("jpn");
    texts = {text("eng", true)};
    refresh();
    creation.setSource("text-0");
    CHECK(!creation.transcribes() && creation.translates());
    const auto gate = dir.filePath("translate-gate");
    qputenv("PLAYER_TEST_TRANSLATE_GATE", QFile::encodeName(gate));
    qputenv("PLAYER_TEST_CREATE", "gpu-translate");
    bool retried = false;
    const auto retry = QObject::connect(&translation, &LocalTranslation::retried, &app, [&] { retried = true; });
    creation.start();
    CHECK(until([&] { return retried; }));
    QElapsedTimer onCpu;
    onCpu.start();
    CHECK(until([&] { return onCpu.elapsed() > 600; }));
    CHECK(creation.worked() > .4 && creation.worked() < onCpu.elapsed() / 1000. + .5);
    CHECK(writeFile(gate, ""));
    CHECK(until(idle) && creation.error().isEmpty() && created == 1);
    QObject::disconnect(retry);
    qunsetenv("PLAYER_TEST_TRANSLATE_GATE");
#endif
    fresh("jpn");
    qputenv("PLAYER_TEST_CREATE", "wait");
    creation.start();
    CHECK(until([&] { return creation.stage() == "Step 1 of 2" && creation.progress() > 0; }) && creation.timeLeft().isEmpty());
    creation.clear();
    CHECK(idle() && !transcription.busy() && texts.isEmpty());

    // The steps someone sees, in order. Choosing a subtitle meanwhile keeps that choice.
    fresh("jpn");
    qputenv("PLAYER_TEST_CREATE", "normal");
    QStringList seen;
    const auto watching = QObject::connect(&creation, &SubtitleCreation::changed, &app, [&] {
        const auto step = creation.busy() ? creation.stage() : QStringLiteral("done");
        if (seen.isEmpty() || seen.last() != step) seen << step;
    });
    creation.start();
    creation.subtitleChosen();
    CHECK(until(idle) && created == 1 && texts.size() == 2 && shown().isEmpty());
    CHECK(seen == QStringList({"", "Step 1 of 2", "Step 2 of 2", "done"}));
    QObject::disconnect(watching);

    // Opening another video stops the job at either step. What was finished stays with the
    // first video, the second gets nothing, and no temporary files are left.
    const auto other = dir.filePath("Other.mkv");
    CHECK(QFile::copy(video, other));
    const auto leftovers = [] { return QDir(QDir::tempPath()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot); };
    for (const auto &[mode, reached, kept] : {std::tuple{"wait", "Step 1 of 2", 0}, {"wait-translate", "Step 2 of 2", 1}}) {
        const QString step = reached;
        fresh("jpn");
        CHECK(until([&] { return leftovers().isEmpty(); }));
        qputenv("PLAYER_TEST_CREATE", mode);
        creation.start();
        CHECK(until([&] { return creation.stage() == step && creation.progress() > 0; }) && !leftovers().isEmpty());
        translation.clear();
        transcription.clear();
        creation.clear();
        translation.setSource(other, {});
        transcription.setSource(other, true, 2, audio);
        creation.setMedia(other, true, audio, {});
        CHECK(idle() && !transcription.busy() && !translation.busy() && creation.error().isEmpty());
        CHECK(creation.available() && creation.source() == "audio" && creation.target() == "es");
        CHECK(until([&] { return leftovers().isEmpty(); }) && idle() && !created && texts.size() == kept);
        CHECK(record.generatedSubtitles().size() == kept && transcription.resultPath().isEmpty());
    }

    // Nobody knows the language until it's heard.
    fresh("und");
    CHECK(creation.language() == "auto" && creation.source() == "audio");
    qputenv("PLAYER_TEST_CREATE", "normal");
    creation.start();
    CHECK(until(idle) && created == 1 && texts.size() == 1 && shown() == "Spanish · Transcribed");
    CHECK(creation.labeledLanguage().isEmpty() && creation.chosenLanguage().isEmpty());
    fresh("und");
    qputenv("PLAYER_TEST_CREATE", "unsure");
    creation.start();
    CHECK(until(idle) && creation.needsLanguage() && !creation.error().isEmpty() && !created);
    creation.refresh();
    CHECK(creation.needsLanguage());
    creation.setLanguage("ja");
    CHECK(!creation.needsLanguage() && creation.error().isEmpty() && creation.target() == "es");
    creation.start();
    CHECK(until(idle) && created == 1 && texts.size() == 2);

    // Auto starts with what the label says, and finds out when that's wrong.
    fresh("jpn");
    qputenv("PLAYER_TEST_CREATE", "mislabeled");
    CHECK(creation.language() == "ja" && creation.labeledLanguage() == "ja" && creation.chosenLanguage().isEmpty());
    creation.setLanguage("ja");
    CHECK(creation.chosenLanguage() == "ja");
    creation.start();
    CHECK(until(idle) && created == 1 && shown() == "Spanish · Translated from Japanese");
    fresh("jpn");
    creation.setLanguage("ja");
    creation.setLanguage("auto");
    CHECK(creation.language() == "ja" && creation.chosenLanguage().isEmpty());
    creation.start();
    CHECK(until(idle) && created == 1 && texts.size() == 1 && shown() == "Spanish · Transcribed");
    CHECK(creation.language() == "es" && creation.labeledLanguage() == "ja");
    // A second try then knows that it has to translate.
    fresh("jpn");
    creation.setTarget("ja");
    translators.remove("index");
    CHECK(creation.missing()["ids"].toStringList().isEmpty() && !creation.translates());
    creation.start();
    CHECK(until(idle) && !created && creation.error().contains("The Spanish subtitles were kept.") && texts.size() == 1 && shown().isEmpty());
    creation.setTarget("ja");
    creation.setSource("audio");
    CHECK(creation.language() == "es" && creation.missing()["ids"].toStringList() == QStringList{"index"});
    creation.start({"index"});
    CHECK(until(idle) && created == 1 && shown() == "Japanese · Translated from Spanish");

    // Scenes in another language are translated as well. Both tracks stay.
    fresh("jpn");
    qputenv("PLAYER_TEST_CREATE", "mixed");
    creation.setTarget("ja");
    creation.setSource("audio");
    CHECK(!creation.translates() && creation.missing()["ids"].toStringList().isEmpty());
    CHECK(creation.plan() == "Player will transcribe the dialogue, then translate the parts that aren’t in Japanese.");
    creation.start();
    CHECK(until(idle) && created == 1 && texts.size() == 2 && creation.error().isEmpty());
    CHECK(texts[0].toMap()["title"] == "Japanese and Spanish · Transcribed" && shown() == "Japanese · Translated from Spanish");
    CHECK(readFile(translation.resultPath()).contains("\nTest.") && readFile(translation.resultPath()).contains("\nSpanish>Japanese Prueba."));
    CHECK(transcription.resultMixed() && creation.has("ja"));
    // In a third language, everything is translated. The model has to see for itself what each line is in.
    creation.setTarget("en");
    CHECK(creation.source() == texts[0].toMap()["key"]);
    creation.start();
    CHECK(until(idle) && created == 2 && shown() == "English · Translated from Japanese and Spanish");
    CHECK(readFile(translation.resultPath()).contains("\n>English Test.") && readFile(translation.resultPath()).contains("\n>English Prueba."));
    // Someone who chose the language gets everything in that one.
    fresh("jpn");
    creation.setTarget("ja");
    creation.setLanguage("ja");
    CHECK(creation.plan() == "Player will transcribe the Japanese dialogue.");
    creation.start();
    CHECK(until(idle) && created == 1 && texts.size() == 1 && shown() == "Japanese · Transcribed" && !transcription.resultMixed());
    // Without a translation, the transcript is what's left.
    fresh("jpn");
    qputenv("PLAYER_TEST_CREATE", "mixed-fail-translate");
    creation.setTarget("ja");
    creation.setSource("audio");
    creation.start();
    CHECK(until(idle) && !created && creation.error().contains("were kept") && shown() == "Japanese and Spanish · Transcribed");
    fresh("jpn");
    qputenv("PLAYER_TEST_CREATE", "mixed-wait-translate");
    creation.setTarget("ja");
    creation.setSource("audio");
    creation.start();
    CHECK(until([&] { return translation.busy() && creation.progress() > 0; }));
    creation.cancel();
    CHECK(idle() && texts.size() == 1 && !created && !translation.busy());
    // Player doesn't download a model for a few scenes on its own. It offers to.
    fresh("jpn");
    qputenv("PLAYER_TEST_CREATE", "mixed");
    translators.remove("index");
    creation.setTarget("ja");
    creation.setSource("audio");
    CHECK(creation.plan() == "Player will transcribe the dialogue. Parts that aren’t in Japanese stay in their language.");
    creation.start();
    CHECK(until(idle) && created == 1 && creation.error().isEmpty() && texts.size() == 1 && shown() == "Japanese and Spanish · Transcribed");
    CHECK(translation.resultPath().isEmpty() && transcription.resultMixed());
    creation.translateRest();
    CHECK(creation.target() == "ja" && creation.source() == texts[0].toMap()["key"] && creation.issue().isEmpty() && creation.existing().isEmpty());
    CHECK(creation.plan() == "Player will translate the parts that aren’t in Japanese.");
    CHECK(creation.missing()["ids"].toStringList() == QStringList{"index"});
    creation.start({"index"});
    CHECK(until(idle) && created == 2 && texts.size() == 2 && shown() == "Japanese · Translated from Spanish");

    // Only the files in the question are downloaded.
    fresh("jpn");
    qputenv("PLAYER_TEST_CREATE", "normal");
    speech.remove("turbo");
    const auto asked = creation.missing()["ids"].toStringList();
    CHECK(asked == QStringList{"turbo"});
    creation.start(asked);
    CHECK(speech.busy() && !translators.busy());
    // Nobody can take away the model for the next step, but its file can still disappear.
    const auto next = translators.resolve("index").path;
    translators.remove("index");
    translators.erase("index");
    CHECK(QFile::exists(next) && !translators.resolve("index").path.isEmpty());
    CHECK(QFile::remove(next));
    CHECK(until(idle) && creation.error().contains("missing") && !translators.busy() && translators.resolve("index").path.isEmpty());
    translators.remove("index");
    CHECK(translators.items().first().toMap()["inUse"] == false);
    // A download started in Settings is left alone.
    speech.remove("turbo");
    creation.start(creation.missing()["ids"].toStringList());
    CHECK(speech.busy() && !translators.busy());
    translators.download({"index"});
    creation.cancel();
    CHECK(idle() && !speech.busy() && translators.busy());
    CHECK(until([&] { return !translators.busy(); }) && !translators.resolve("index").path.isEmpty());
    // Not even when the job's own download came from the same place.
    speech.remove("small");
    translators.remove("index");
    creation.start(creation.missing()["ids"].toStringList());
    translators.download({"index"});
    CHECK(creation.busy() && speech.busy() && translators.busy());
    bool own = false;
    QObject::connect(&speech, &TranscriptionModels::changed, &creation, [&] {
        if (own || speech.busy()) return;
        own = true;
        QMetaObject::invokeMethod(&speech, [&] {
            holding = true;
            speech.download({"small"});
            if (creation.busy()) creation.cancel();
        }, Qt::DirectConnection);
    });
    CHECK(until([&] { return own; }) && idle() && speech.busy());
    release();
    CHECK(until([&] { return !speech.busy() && !translators.busy(); }) && !speech.resolve("small").path.isEmpty());

    // A linked file that's gone.
    fresh("spa");
    speech.remove("turbo");
    speech.remove("small");
    CHECK(writeFile(dir.filePath("own.bin"), "test"));
    speech.link("turbo", QUrl::fromLocalFile(dir.filePath("own.bin")));
    CHECK(until([&] { return !speech.busy(); }) && speech.error().isEmpty() && creation.missing()["links"].toStringList().isEmpty());
    CHECK(QFile::rename(dir.filePath("own.bin"), dir.filePath("away.bin")));
    CHECK(creation.missing()["links"].toStringList() == QStringList{dir.filePath("own.bin")});

    // With the language detector, Player reads subtitles that don't say which language they're in.
    {
        const auto path = [&](const char *name) { return dir.filePath(name); };
        const auto write = [&](const char *name, const char *language, int lines) { return writeFile(path(name), testSubtitles(QStringList(lines, language))); };
        CHECK(write("one.srt", "ja", 8) && write("two.srt", "es", 8) && write("three.srt", "ja", 2) && write("four.srt", "es", 8));
        const auto track = [&](const char *name, const char *lang, bool selected = false) {
            return QVariantMap{{"key", name}, {"external", path(name)}, {"codec", "subrip"}, {"lang", lang}, {"label", name}, {"selected", selected}};
        };
        LocalTranscription hearing(speech, record, attach, helper, path("transcriptions"));
        LocalTranslation knowing(translators, record, attach, helper, path("translations"), testDetector);
        SubtitleCreation smart(hearing, knowing, speech, translators, [&] { return memory; });
        int read = 0;
        QObject::connect(&smart, &SubtitleCreation::identified, &app, [&] { ++read; });
        const auto show = [&](const QString &file, const QVariantList &tracks) {
            knowing.setSource(file, tracks);
            smart.setMedia(file, true, {}, tracks);
        };
        show(video, {track("one.srt", "", true), track("two.srt", "und"), track("three.srt", ""), track("four.srt", "eng")});
        CHECK(smart.language() == "auto" && !read && !smart.has("es"));
        smart.refresh();
        CHECK(smart.plan().contains("finding out") && smart.identify() && smart.detecting() && !smart.unsure() && smart.detectedLanguage().isEmpty());
        CHECK(until([&] { return read > 0; }) && read == 1 && !smart.identify());
        // One became Japanese, two turned out to be Spanish already, and three is too short to tell. The label of four counts.
        CHECK(smart.source() == "one.srt" && smart.language() == "ja" && smart.plan().contains("Japanese") && smart.has("es"));
        CHECK(!smart.detecting() && smart.detectedLanguage() == "ja");
        CHECK(smart.sources().size() == 3 && smart.sources()[2].toMap()["name"] == "English subtitles (file next to the video)");
        // A language that Player found isn't on the label. Files that would have the same name show which one they are.
        CHECK(smart.sources()[0].toMap()["name"] == "Subtitles (one.srt)" && smart.sources()[1].toMap()["name"] == "Subtitles (three.srt)");
        CHECK(smart.asksLanguage() && smart.textSource("ja") == "one.srt" && smart.textSource("en") == "four.srt");
        // What Player found out stays when the tracks are listed again, and anyone can correct it.
        show(video, {track("one.srt", "", true), track("two.srt", "und"), track("three.srt", ""), track("four.srt", "eng")});
        CHECK(smart.language() == "ja" && smart.has("es"));
        smart.setLanguage("en");
        qputenv("PLAYER_TEST_CREATE", "normal");
        smart.start(smart.missing()["ids"].toStringList());
        CHECK(smart.busy() && until([&] { return !smart.busy(); }) && smart.error().isEmpty());
        CHECK(readFile(knowing.resultPath()).contains("English>Spanish ja 1"));
        smart.reset();
        smart.start();
        CHECK(until([&] { return !smart.busy(); }) && readFile(knowing.resultPath()).contains("Japanese>Spanish ja 1"));
        // When the job reads a text that doesn't match its label, someone has to say which is right.
        const auto offers = [&](const char *code) {
            for (const auto &entry : smart.languages()) if (entry.toMap()["code"] == code) return true;
            return false;
        };
        for (const char *answer : {"en", "sr"}) {
            smart.setSource("four.srt");
            CHECK(smart.issue().isEmpty());
            smart.start();
            CHECK(until([&] { return !smart.busy(); }) && smart.needsLanguage() && smart.error().contains("labeled English") && smart.error().contains("like Spanish"));
            CHECK(smart.language() == "auto" && smart.asksLanguage() && smart.issue().isEmpty() && offers(answer) && offers("es"));
            CHECK(smart.unsure() && smart.detectedLanguage().isEmpty());
            // Trying again without an answer changes nothing.
            smart.start();
            CHECK(until([&] { return !smart.busy(); }) && smart.needsLanguage());
            smart.setLanguage("es");
            CHECK(smart.issue().contains("already in Spanish"));
            smart.setLanguage(answer);
            CHECK(smart.issue().isEmpty() && !smart.needsLanguage());
            smart.start();
            CHECK(until([&] { return !smart.busy(); }) && smart.error().isEmpty());
            // The model gets no name for a language it isn't made for.
            CHECK(readFile(knowing.resultPath()).contains(QByteArray(answer) == "en" ? "English>Spanish es 1" : "\n>Spanish es 1"));
            smart.reset();
        }
        // Too little text. The choice made by hand works.
        smart.setSource("three.srt");
        CHECK(smart.language() == "auto" && smart.issue().isEmpty() && smart.unsure() && smart.detectedLanguage().isEmpty());
        smart.start();
        CHECK(until([&] { return !smart.busy(); }) && smart.needsLanguage() && !smart.error().isEmpty());
        smart.setLanguage("ja");
        CHECK(!smart.needsLanguage() && smart.error().isEmpty());
        smart.start();
        CHECK(until([&] { return !smart.busy(); }) && smart.error().isEmpty() && readFile(knowing.resultPath()).contains("Japanese>Spanish ja 1"));
        // A choice made while Player is still reading stays. Another video starts from nothing, even with the same track names.
        read = 0;
        show(path("Another.mkv"), {});
        CHECK(QFile::copy(video, path("Another.mkv")));
        show(video, {track("one.srt", "", true), track("two.srt", ""), track("four.srt", "eng")});
        CHECK(smart.language() == "auto" && smart.identify());
        smart.setSource("four.srt");
        CHECK(until([&] { return read > 0; }) && smart.source() == "four.srt" && smart.has("es"));
        show(path("Another.mkv"), {track("one.srt", "", true)});
        CHECK(smart.language() == "auto" && !smart.has("es"));
        CHECK(smart.identify());
        smart.clear();
        QCoreApplication::processEvents();
        CHECK(read == 1);

        // Subtitles that are already in the wanted language don't disappear without a reason. These ones
        // don't say it, in the encoding of older files, and neither does the audio.
        auto older = testSubtitles(QStringList(8, "es"));
        older.replace("more words", "m\xE1s palabras");
        CHECK(!older.isValidUtf8() && writeFile(path("Harbor Lights.srt"), older) && writeFile(path("Harbor Lights.es.srt"), older));
        const QVariantList sound{QVariantMap{{"trackId", 1}, {"key", "sound"}, {"stream", 1}, {"selected", true}}};
        const auto open = [&](QVariantList tracks) {
            for (int i = 0; i < tracks.size(); ++i) {
                auto fields = tracks[i].toMap();
                fields["trackId"] = i + 1;
                tracks[i] = fields;
            }
            smart.setMedia({}, false, {}, {});
            read = 0;
            knowing.setSource(video, tracks);
            hearing.setSource(video, true, 2, sound);
            smart.setMedia(video, true, sound, tracks);
            smart.refresh();
            return !smart.identify() || until([&] { return read > 0; });
        };
        const auto keys = [&] {
            QStringList list;
            for (const auto &entry : smart.sources()) list << entry.toMap()["key"].toString();
            return list;
        };
        const auto refusals = [&] {
            QStringList list;
            for (const auto &entry : smart.refused()) list << entry.toMap()["name"].toString() + ": " + entry.toMap()["reason"].toString();
            return list;
        };
        for (const auto &[file, label] : {std::pair("Harbor Lights.srt", ""), std::pair("Harbor Lights.es.srt", "spa")}) {
            CHECK(open({track(file, label)}) && smart.target() == "es" && smart.source() == "audio" && keys() == QStringList{"audio"});
            CHECK(refusals() == QStringList{QString(file) + ": Already in Spanish"});
            CHECK(smart.existing() == QVariantMap({{"trackId", 1}, {"language", "Spanish"}, {"selected", false},
                {"text", QString(file) + (*label ? "." : ". Player detected Spanish in this file.")}}));
            // Another language can be made from them.
            smart.setTarget("en");
            CHECK(smart.sources().last().toMap()["name"] == QString(*label ? "Spanish subtitles" : "Subtitles") + " (file next to the video)");
            CHECK(smart.existing().isEmpty() && smart.source() == file && smart.refused().isEmpty());
            // Player uses the language it found, but only one that someone chose counts as a choice.
            const QString found = *label ? "" : "es";
            CHECK(smart.language() == "es" && smart.chosenLanguage().isEmpty() && smart.detectedLanguage() == found && !smart.unsure());
            smart.setLanguage("ja");
            CHECK(smart.language() == "ja" && smart.chosenLanguage() == "ja" && smart.detectedLanguage() == found && smart.plan().contains("Japanese"));
            // Auto goes back to it.
            smart.setLanguage("auto");
            CHECK(smart.language() == "es" && smart.chosenLanguage().isEmpty() && smart.plan().contains("Spanish"));
            // So can new ones in the same language, from the audio.
            smart.setTarget("es");
            CHECK(smart.source() == "audio" && smart.issue().isEmpty());
        }
        // The ones on screen come first.
        CHECK(open({track("two.srt", ""), track("Harbor Lights.es.srt", "spa", true)}) && smart.existing()["text"] == "Harbor Lights.es.srt." &&
              smart.existing()["trackId"] == 2 && smart.existing()["selected"].toBool());
        // Signs leave out the dialogue, Player can't tell what three is in, and image subtitles have no text.
        auto signs = track("four.srt", "spa"), images = track("two.srt", "eng");
        signs["title"] = "Signs & Songs";
        images["codec"] = "hdmv_pgs_subtitle";
        CHECK(open({signs, track("three.srt", ""), images}) && smart.existing().isEmpty() && !smart.has("es"));
        CHECK(keys() == QStringList({"audio", "three.srt"}) && refusals() == QStringList({"four.srt: Already in Spanish", "two.srt: Image subtitles"}));
        // Tracks without a file of their own say so, and only what sets them apart.
        auto inside = track("", "eng"), full = track("", "eng"), forced = track("", "eng"), elsewhere = track("", "fre");
        for (auto *entry : {&inside, &full, &forced}) {
            (*entry)["external"] = QString();
            (*entry)["stream"] = 2;
        }
        inside["key"] = "a";
        full["key"] = "b";
        forced["key"] = "c";
        full["title"] = "Commentary";
        forced["forced"] = true;
        elsewhere["external"] = path("Other/Harbor.srt");
        elsewhere["key"] = "d";
        CHECK(QDir(dir.path()).mkdir("Other") && QFile::copy(path("four.srt"), path("Other/Harbor.srt")));
        const auto titles = [&] {
            QStringList list;
            for (const auto &entry : smart.sources()) list << entry.toMap()["name"].toString();
            return list;
        };
        CHECK(open({inside, full, forced, elsewhere}) && titles() == QStringList({"Audio", "English subtitles (in the video)",
            "English subtitles · Commentary (in the video)", "English subtitles · Forced (in the video)", "French subtitles (file in another folder)"}));
        auto twin = inside;
        twin["key"] = "e";
        CHECK(open({inside, twin}) && titles() == QStringList({"Audio", "English subtitles (track 1 in the video)", "English subtitles (track 2 in the video)"}));
        smart.setTarget("en");
        CHECK(smart.existing()["text"] == "They’re inside the video file." && smart.existing()["trackId"] == 1);
        CHECK(open({full}));
        smart.setTarget("en");
        CHECK(smart.existing()["text"] == "“Commentary”, inside the video file.");
        // Nor does it count when the text turned out not to match the label.
        CHECK(write("wrong.srt", "en", 8) && open({track("wrong.srt", "spa")}) && smart.has("es"));
        smart.setTarget("en");
        smart.start();
        CHECK(until([&] { return !smart.busy(); }) && smart.needsLanguage());
        smart.setTarget("es");
        CHECK(smart.existing().isEmpty() && !smart.has("es") && refusals().isEmpty() && keys() == QStringList({"audio", "wrong.srt"}));
    }
    return 0;
}
