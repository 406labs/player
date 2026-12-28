#include "SimulatedDetector.h"
#include "SimulatedHelper.h"
#include "SubtitleQueue.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QProcess>
#include <QSettings>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>

using State = SubtitleQueue::State;

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    if (qEnvironmentVariableIsSet("PLAYER_TEST_CREATE")) return simulate();
    QTemporaryDir dir;
    CHECK(dir.isValid() && QDir(dir.path()).mkdir("temp") && QDir(dir.path()).mkdir("Tides"));
    for (const char *name : {"TMPDIR", "TEMP", "TMP"}) qputenv(name, QFile::encodeName(dir.filePath("temp")));
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path());
    QCoreApplication::setOrganizationName("test");
    QSettings settings;
    settings.setValue("playbackSettings/subtitleLanguage", "es");
    const auto path = [&](const QString &name) { return QFileInfo(dir.path()).canonicalFilePath() + "/Tides/" + name; };
    const auto srt = QByteArray("1\n00:00:00,500 --> 00:00:01,000\nHello.\n\n");

    // Tracks as playback lists them.
    {
        CHECK(writeFile(path("Harbor 1.mkv"), "x") && writeFile(path("Harbor 10.mkv"), "x"));
        for (const char *name : {"Harbor 1.srt", "Harbor 1.es-MX.forced.srt", "Harbor 1.signs.es.srt", "Harbor 1.[ja].sdh.ass", "Harbor 1.sup",
                                 "Harbor 10.es.srt", "Harbor 1.txt", "Lighthouse.es.srt"}) CHECK(writeFile(path(name), srt));
        const QByteArray probe = R"({"streams":[
            {"index":0,"codec_name":"h264","codec_type":"video","disposition":{"attached_pic":0},"tags":{}},
            {"index":1,"codec_name":"aac","codec_type":"audio","disposition":{"default":0},"tags":{"language":"jpn"}},
            {"index":2,"codec_name":"ac3","codec_type":"audio","disposition":{"default":1,"comment":1},"tags":{"language":"eng","title":"Crew"}},
            {"index":3,"codec_name":"ass","codec_type":"subtitle","disposition":{"forced":1},"tags":{"language":"eng"}}],
            "format":{"duration":"61.5","start_time":"1.4"}})";
        PlaybackRecord record;
        auto found = VideoTracks::parse(probe, path("Harbor 1.mkv"), record);
        CHECK(found.hasVideo && found.duration == 61.5 && found.start == 1.4 && found.audio.size() == 2 && found.subtitles.size() == 6);
        const auto japanese = found.audio[0].toMap(), crew = found.audio[1].toMap(), inside = found.subtitles[0].toMap();
        CHECK(japanese["key"] == PlaybackStore::trackKey(true, 1, 1, "aac", {}, "jpn") && japanese["stream"] == 1);
        CHECK(!japanese["selected"].toBool() && crew["selected"].toBool() && crew["commentary"].toBool());
        CHECK(inside["codec"] == "ass" && inside["lang"] == "eng" && inside["forced"].toBool() && !inside["selected"].toBool());
        const auto beside = [&](const QString &name) {
            for (const auto &entry : std::as_const(found.subtitles))
                if (entry.toMap()["external"] == path(name)) return entry.toMap();
            return QVariantMap{};
        };
        CHECK(found.subtitles[1].toMap() == beside("Harbor 1.srt") && beside("Harbor 1.srt")["lang"].toString().isEmpty());
        CHECK(beside("Harbor 1.srt")["key"] == PlaybackStore::trackKey(false, 0, -1, {}, {}, {}, path("Harbor 1.srt")));
        CHECK(beside("Harbor 1.es-MX.forced.srt")["lang"] == "es-mx" && beside("Harbor 1.es-MX.forced.srt")["forced"].toBool());
        CHECK(beside("Harbor 1.signs.es.srt")["title"] == "signs" && beside("Harbor 1.signs.es.srt")["lang"] == "es");
        CHECK(beside("Harbor 1.[ja].sdh.ass")["lang"] == "ja" && beside("Harbor 1.[ja].sdh.ass")["hearing-impaired"].toBool());
        CHECK(!LocalTranslation::issue(path("Harbor 1.mkv"), beside("Harbor 1.sup")).isEmpty());
        CHECK(LocalTranslation::issue(path("Harbor 1.mkv"), beside("Harbor 1.srt")).isEmpty());
        // Another video's subtitles have this one's name in theirs.
        CHECK(beside("Harbor 10.es.srt").isEmpty() && VideoTracks::beside(path("Harbor 10.mkv")) == QStringList{path("Harbor 10.es.srt")});
        // Choices made while watching.
        record.audioKey = "embedded:1:aac:Named differently";
        record.externalSubtitles = {path("Lighthouse.es.srt"), path("Gone.srt")};
        found = VideoTracks::parse(probe, path("Harbor 1.mkv"), record);
        CHECK(found.audio[0].toMap()["selected"].toBool() && !found.audio[1].toMap()["selected"].toBool());
        CHECK(found.subtitles.size() == 7 && !beside("Lighthouse.es.srt").isEmpty());
        // Music with a cover isn't a video.
        CHECK(!VideoTracks::parse(R"({"streams":[{"index":0,"codec_type":"video","disposition":{"attached_pic":1}},
            {"index":1,"codec_type":"audio"}],"format":{}})", path("Harbor 1.mkv"), {}).hasVideo);
        CHECK(!VideoTracks::parse("", path("Harbor 1.mkv"), {}).hasVideo);
    }

    // Short clips: Japanese, Japanese with English subtitles inside, Japanese with Spanish ones beside, and unlabeled.
    const auto japanese = path("Tides 1.mkv"), english = path("Tides 2.mkv"), spanish = path("Tides 3.mkv"), gone = path("Tides 4.mkv"),
               unlabeled = path("Tides 5.mkv"), broken = path("Tides 6.mkv"), text = dir.filePath("text.srt");
    CHECK(writeFile(text, srt) && writeFile(path("Tides 3.es.srt"), srt) && writeFile(broken, "not a video"));
    const auto ffmpeg = [](const QStringList &args) { return QProcess::execute("ffmpeg", QStringList{"-nostdin", "-v", "error"} + args) == 0; };
    CHECK(ffmpeg({"-f", "lavfi", "-i", "color=black:s=64x64:r=2:d=2", "-f", "lavfi", "-i", "aevalsrc=0.1:s=16000:d=2", "-map", "0:v", "-map", "1:a",
        "-c:v", "ffv1", "-c:a", "pcm_s16le", "-metadata:s:a:0", "language=jpn", japanese}));
    CHECK(QFile::copy(japanese, spanish));
    CHECK(ffmpeg({"-i", japanese, "-i", text, "-map", "0", "-map", "1", "-c", "copy", "-metadata:s:s:0", "language=eng", english}));
    CHECK(ffmpeg({"-i", japanese, "-map", "0", "-c", "copy", "-metadata:s:a:0", "language=und", unlabeled}));

    int downloads = 0;
    QTcpServer server;
    CHECK(server.listen(QHostAddress::LocalHost, 0));
    QObject::connect(&server, &QTcpServer::newConnection, &app, [&] {
        auto *client = server.nextPendingConnection();
        QObject::connect(client, &QTcpSocket::readyRead, client, [&, client] {
            client->readAll();
            ++downloads;
            client->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: 4\r\n\r\ntest");
            client->disconnectFromHost();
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

    SubtitleTurn turn;
    qint64 space = -1;
    QStringList kept;
    SubtitleQueue::Setup setup;
    setup.keep = [&](const QString &video, const GeneratedSubtitle &track) {
        kept << QFileInfo(video).completeBaseName() + " " + track.title();
        const PlaybackStore store;
        auto record = store.load(video);
        record.rememberGenerated(track);
        return store.save(video, record);
    };
    setup.space = [&](const QString &) { return space; };
    setup.whisper = setup.translator = helper;
    setup.transcriptions = dir.filePath("transcriptions");
    setup.translations = dir.filePath("translations");
    SubtitleQueue queue(speech, translators, turn, setup);

    // The open video, which has jobs of its own.
    PlaybackRecord record;
    QStringList opened;
    const auto attach = [&](const GeneratedSubtitle &track, bool) { opened << track.title(); return true; };
    LocalTranscription transcription(speech, record, attach, helper, dir.filePath("open"));
    LocalTranslation translation(translators, record, attach, helper, dir.filePath("open"));
    SubtitleCreation creation(transcription, translation, speech, translators, [] { return 1LL << 40; }, &turn);
    const auto open = [&](const QString &video, const QString &language) {
        const QVariantList audio{QVariantMap{{"trackId", 1}, {"stream", 1}, {"key", "audio"}, {"lang", language}, {"selected", true}}};
        translation.setSource(video, {});
        transcription.setSource(video, true, 2, audio);
        creation.setMedia(video, true, audio, {});
    };
    // One job at a time, whoever asked for it.
    bool overlap = false;
    const auto watch = [&] { overlap |= creation.busy() && queue.work().busy() && transcription.busy(); };
    QObject::connect(&creation, &SubtitleCreation::changed, &app, watch);
    QObject::connect(&queue, &SubtitleQueue::changed, &app, watch);

    const auto until = [&](auto condition) {
        QElapsedTimer clock;
        clock.start();
        while (!condition() && clock.elapsed() < 8000) app.processEvents(QEventLoop::AllEvents, 10);
        return condition();
    };
    const auto done = [&] { return !queue.active(); };
    const auto item = [&](const QString &video) {
        for (const auto &entry : queue.items()) if (entry.file == video) return entry;
        return SubtitleQueue::Item{};
    };
    const auto saved = [](const QString &video) {
        QStringList titles;
        const auto tracks = PlaybackStore().load(video).generatedSubtitles();
        for (const auto &track : tracks) titles << track.title();
        titles.sort();
        return titles;
    };
    const auto leftovers = [] { return QDir(QDir::tempPath()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot); };
    const auto forget = [&](const QString &video) { return PlaybackStore().save(video, {}); };
    SubtitleQueue::Choice choice;
    choice.target = "es";

    // Nothing is downloaded without asking.
    qputenv("PLAYER_TEST_CREATE", "normal");
    queue.add({japanese}, choice);
    CHECK(until([&] { return !queue.paused().isEmpty(); }) && !downloads && item(japanese).state == State::Waiting && queue.active());

    // Each video gets what it needs, and one that can't be used doesn't stop the rest.
    queue.add({japanese, english, spanish, gone, unlabeled, broken}, choice, {"turbo", "index"});
    CHECK(queue.items().size() == 6 && until(done) && downloads == 2 && queue.paused().isEmpty());
    CHECK(item(japanese).state == State::Ready && saved(japanese) == QStringList({"Japanese · Transcribed", "Spanish · Translated from Japanese"}));
    CHECK(item(english).state == State::Ready && saved(english) == QStringList{"Spanish · Translated from English"});
    CHECK(item(spanish).state == State::Skipped && item(spanish).note.contains("Spanish") && saved(spanish).isEmpty());
    CHECK(item(gone).state == State::Failed && !item(gone).note.isEmpty());
    CHECK(item(unlabeled).state == State::Ready && saved(unlabeled) == QStringList{"Spanish · Transcribed"});
    CHECK(item(broken).state == State::Failed && item(broken).note.contains("read"));
    CHECK(kept.size() == 4 && kept.first().startsWith("Tides 1") && kept.last().startsWith("Tides 5"));
    CHECK(readFile(PlaybackStore().load(english).externalSubtitles.value(0)).contains("English>Spanish Hello."));
    CHECK(!creation.busy() && opened.isEmpty() && until([&] { return leftovers().isEmpty(); }));

    // Choosing the same videos again only makes what's missing.
    CHECK(QFile::copy(japanese, gone));
    queue.add({japanese, english, gone}, choice);
    CHECK(until(done) && item(japanese).state == State::Skipped && item(english).state == State::Skipped && item(gone).state == State::Ready);
    // Someone can still ask for a specific source.
    choice.source = "audio";
    queue.add({spanish}, choice);
    choice.source = "en";
    queue.add({japanese}, choice);
    CHECK(until(done) && item(spanish).state == State::Ready && saved(spanish).size() == 2);
    CHECK(item(japanese).state == State::Skipped && item(japanese).note.contains("English"));
    choice.source.clear();

    // The open video goes first, but the queue finishes its current one.
    const auto gate = dir.filePath("gate");
    qputenv("PLAYER_TEST_GATE", QFile::encodeName(gate));
    CHECK(forget(japanese) && forget(gone));
    QDir(dir.filePath("transcriptions")).removeRecursively();
    queue.add({japanese, gone}, choice);
    CHECK(until([&] { return queue.work().stage() == "Step 1 of 2" && queue.work().progress() > 0; }));
    open(unlabeled, "spa");
    creation.start();
    CHECK(creation.busy() && creation.progress() < 0 && !creation.status().isEmpty() && creation.error().isEmpty());
    // Leaving the line doesn't take the models away from the queue.
    creation.cancel();
    CHECK(!creation.busy());
    speech.remove("turbo");
    translators.remove("index");
    CHECK(!speech.resolve("turbo").path.isEmpty() && !translators.resolve("index").path.isEmpty());
    creation.start();
    CHECK(creation.busy() && !transcription.busy());
    State second = State::Ready;
    QObject::connect(&transcription, &LocalTranscription::generated, &app, [&] { second = item(gone).state; });
    CHECK(writeFile(gate, "go") && until([&] { return !creation.busy(); }));
    CHECK(second == State::Waiting && item(japanese).state == State::Ready && opened.value(0) == "Spanish · Transcribed");
    CHECK(until(done) && item(gone).state == State::Ready && !overlap);
    // Cancelling while waiting, or opening another video, leaves nothing behind. The queue goes on to its next video.
    for (const bool another : {false, true}) {
        CHECK(QFile::remove(gate) && forget(japanese) && forget(gone));
        QDir(dir.filePath("transcriptions")).removeRecursively();
        opened.clear();
        open(unlabeled, "spa");
        queue.add({japanese, gone}, choice);
        CHECK(until([&] { return queue.work().stage() == "Step 1 of 2" && queue.work().progress() > 0; }));
        creation.start();
        CHECK(creation.busy() && !transcription.busy());
        if (another) {
            translation.clear();
            transcription.clear();
            creation.clear();
            open(english, "spa");
        } else creation.cancel();
        CHECK(!creation.busy() && creation.status().isEmpty() && creation.error().isEmpty() && creation.available());
        CHECK(queue.work().busy() && item(gone).state == State::Waiting);
        CHECK(writeFile(gate, "go") && until(done) && item(japanese).state == State::Ready && item(gone).state == State::Ready);
        CHECK(!creation.busy() && opened.isEmpty() && saved(gone).size() == 2);
    }
    qunsetenv("PLAYER_TEST_GATE");

    // Stopping one video, and then all of them. Finished subtitles stay.
    const auto again = [&] {
        for (const auto &video : {japanese, gone, unlabeled}) if (!forget(video)) return false;
        return QDir(dir.filePath("transcriptions")).removeRecursively();
    };
    CHECK(again());
    qputenv("PLAYER_TEST_CREATE", "wait-translate");
    queue.add({japanese, gone, unlabeled}, choice);
    CHECK(until([&] { return queue.work().stage() == "Step 2 of 2"; }) && item(japanese).state == State::Working);
    queue.cancel(unlabeled);
    queue.cancel(japanese);
    CHECK(item(japanese).state == State::Stopped && item(unlabeled).state == State::Stopped && queue.active());
    CHECK(until([&] { return item(gone).state == State::Working && queue.work().stage() == "Step 2 of 2"; }));
    CHECK(saved(japanese) == QStringList{"Japanese · Transcribed"});
    queue.stop();
    CHECK(done() && item(gone).state == State::Stopped && !queue.work().busy() && until([&] { return leftovers().isEmpty(); }));
    qputenv("PLAYER_TEST_CREATE", "normal");
    queue.retry(gone);
    CHECK(until(done) && item(gone).state == State::Ready && saved(gone).size() == 2 && item(japanese).state == State::Stopped);

    // A language that can't be told apart waits for an answer. The others continue.
    CHECK(again());
    qputenv("PLAYER_TEST_CREATE", "unsure");
    queue.add({unlabeled, japanese}, choice);
    CHECK(until(done) && item(unlabeled).state == State::Failed && item(unlabeled).needsLanguage && item(japanese).state == State::Ready);
    queue.retry(unlabeled, "ja");
    CHECK(until(done) && item(unlabeled).state == State::Ready && !item(unlabeled).needsLanguage && saved(unlabeled).size() == 2);

    // A full disk stops the queue before the next video, and nothing is lost.
    CHECK(again());
    qputenv("PLAYER_TEST_CREATE", "normal");
    const auto full = QObject::connect(&queue, &SubtitleQueue::changed, &app, [&] { if (item(japanese).state == State::Ready) space = 1000; });
    queue.add({japanese, gone, english}, choice);
    CHECK(until([&] { return !queue.paused().isEmpty(); }) && queue.paused().contains("disk"));
    CHECK(item(japanese).state == State::Ready && saved(japanese).size() == 2 && item(gone).state == State::Waiting && saved(gone).isEmpty());
    QObject::disconnect(full);
    space = -1;
    queue.resume();
    CHECK(until(done) && queue.paused().isEmpty() && item(gone).state == State::Ready && item(english).state == State::Skipped);

    // A model that was removed after its download has to be asked about again.
    CHECK(again());
    downloads = 0;
    speech.remove("turbo");
    queue.add({japanese}, choice);
    CHECK(until([&] { return !queue.paused().isEmpty(); }) && !downloads && item(japanese).state == State::Waiting);
    queue.resume({"turbo"});
    CHECK(until(done) && downloads == 1 && item(japanese).state == State::Ready);
    // A download from Settings goes first.
    CHECK(again());
    speech.download({"small"});
    queue.add({japanese}, choice);
    CHECK(until(done) && item(japanese).state == State::Ready && !speech.resolve("small").path.isEmpty() && !overlap);

    // With the language detector, subtitles without a language are worth more than the audio.
    {
        const auto written = path("Tides 7.mkv"), already = path("Tides 8.mkv"), wrong = path("Tides 9.mkv"), brief = path("Tides 10.mkv");
        for (const auto &video : {written, already, wrong, brief}) CHECK(QFile::copy(japanese, video));
        CHECK(writeFile(path("Tides 7.srt"), testSubtitles(QStringList(8, "en"))) && writeFile(path("Tides 8.srt"), testSubtitles(QStringList(8, "es"))));
        CHECK(writeFile(path("Tides 9.en.srt"), testSubtitles(QStringList(8, "es"))) && writeFile(path("Tides 10.srt"), testSubtitles({"en", "en"})));
        bool installed = true;
        setup.detector = [&] { return installed ? testDetector() : nullptr; };
        SubtitleQueue smart(speech, translators, turn, setup);
        const auto state = [&](const QString &video) {
            for (const auto &entry : smart.items()) if (entry.file == video) return entry;
            return SubtitleQueue::Item{};
        };
        const auto finished = [&] { return !smart.active(); };
        smart.add({written, already, wrong, brief}, choice);
        CHECK(until(finished) && state(written).state == State::Ready && saved(written) == QStringList{"Spanish · Translated from English"});
        CHECK(state(already).state == State::Skipped && state(already).note.contains("Spanish") && saved(already).isEmpty());
        // A label that doesn't match the text waits for an answer. The others continue.
        CHECK(state(wrong).state == State::Failed && state(wrong).needsLanguage && state(wrong).note.contains("labeled English") && saved(wrong).isEmpty());
        smart.retry(wrong, "es");
        CHECK(until(finished) && state(wrong).state == State::Skipped && state(wrong).note.contains("Spanish") && saved(wrong).isEmpty());
        smart.retry(wrong, "en");
        CHECK(until(finished) && state(wrong).state == State::Ready && saved(wrong) == QStringList{"Spanish · Translated from English"});
        CHECK(state(brief).state == State::Ready && saved(brief) == QStringList({"Japanese · Transcribed", "Spanish · Translated from Japanese"}));
        // Asking for a language finds it, whatever the label says.
        CHECK(forget(written));
        choice.source = "en";
        smart.add({written, already}, choice);
        CHECK(until(finished) && state(written).state == State::Ready && state(already).state == State::Skipped && state(already).note.contains("English"));
        choice.source.clear();
        // Stopping while Player is still reading.
        CHECK(forget(written));
        bool stopped = false;
        const auto early = QObject::connect(&smart, &SubtitleQueue::changed, &app, [&] {
            if (!stopped && state(written).state == State::Working) { stopped = true; QMetaObject::invokeMethod(&smart, &SubtitleQueue::stop, Qt::QueuedConnection); }
        });
        smart.add({written, already}, choice);
        CHECK(until([&] { return stopped && finished(); }) && state(written).state == State::Stopped && saved(written).isEmpty());
        QObject::disconnect(early);
        // Without the detector, the audio is the safer choice.
        installed = false;
        smart.add({written}, choice);
        CHECK(until(finished) && saved(written) == QStringList({"Japanese · Transcribed", "Spanish · Translated from Japanese"}));
    }

    // Results that can't be saved with their video aren't reported as ready.
    CHECK(forget(japanese));
    SubtitleQueue refusing(speech, translators, turn, {[](const QString &, const GeneratedSubtitle &) { return false; }, {}, helper, helper,
        dir.filePath("transcriptions"), dir.filePath("translations")});
    refusing.add({japanese}, choice);
    CHECK(until([&] { return !refusing.active(); }) && refusing.items().first().state == State::Failed && saved(japanese).isEmpty());
    CHECK(until([&] { return leftovers().isEmpty(); }));
    return 0;
}
