#include "SimulatedDetector.h"
#include "SimulatedHelper.h"
#include "SubtitleBatch.h"
#include <QCoreApplication>
#include <QDir>
#include <QProcess>
#include <QScopeGuard>
#include <QSemaphore>
#include <QSettings>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <atomic>

using State = SubtitleQueue::State;

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    if (qEnvironmentVariableIsSet("PLAYER_TEST_CREATE")) return simulate();
    // Answers come at once here. DriveChecks.inc has the late ones.
    DriveQuestion::patience = 10000;
    QTemporaryDir dir;
    CHECK(dir.isValid() && useTemporaryFolder(dir.filePath("temp")) && QDir(dir.path()).mkdir("Tides"));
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
        // A link has those of the file it leads to, named after that file, and its own. Windows makes a shortcut here instead.
        const auto linked = QFileInfo(dir.path()).canonicalFilePath() + "/Shelf/Buoy.mkv";
        CHECK(QDir(dir.path()).mkdir("Shelf") && writeFile(QFileInfo(linked).path() + "/Buoy.fr.srt", srt));
        if (QFile::link(path("Harbor 1.mkv"), linked) && QFileInfo(linked).isSymbolicLink()) {
            auto usual = found;
            found = {};
            found.addOutside(linked, {});
            CHECK(found.subtitles.size() == 6 && found.subtitles.last().toMap()["external"] == QFileInfo(linked).path() + "/Buoy.fr.srt");
            CHECK(beside("Harbor 1.signs.es.srt")["title"] == "signs" && beside("Harbor 1.signs.es.srt")["lang"] == "es");
            found = usual;
        }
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
    // A download that doesn't start until the test says so.
    bool slow = false;
    QTcpSocket *held = nullptr;
    QTcpServer server;
    CHECK(server.listen(QHostAddress::LocalHost, 0));
    const auto send = [](QTcpSocket *client) {
        client->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: 4\r\n\r\ntest");
        client->disconnectFromHost();
    };
    QObject::connect(&server, &QTcpServer::newConnection, &app, [&] {
        auto *client = server.nextPendingConnection();
        QObject::connect(client, &QTcpSocket::readyRead, client, [&, client] {
            client->readAll();
            ++downloads;
            if (slow) held = client;
            else send(client);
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
    setup.keep = [&](const QString &video, const GeneratedSubtitle &track, const PlaybackRecord &saved) {
        kept << QFileInfo(video).completeBaseName() + " " + track.title();
        return SubtitleQueue::store(video, track, saved);
    };
    setup.space = [&](const QString &) { return space; };
    setup.programs = {helper, helper, dir.filePath("transcriptions"), dir.filePath("translations"), {}};
    SubtitleQueue queue(speech, translators, turn, setup);

    // The open video, which has jobs of its own.
    PlaybackRecord record;
    QStringList opened;
    const auto attach = [&](const GeneratedSubtitle &track, bool, const auto &done) { opened << track.title(); done(true); };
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

    // The queue doesn't show its programs, but its status says whether it's FFmpeg's or the helper's turn.
    const auto until = [&](auto condition) { return waitUntil(condition, {&queue, &creation, &transcription, &translation, &speech, &translators}); };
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
    // A failed check alone doesn't tell what went wrong with a video.
    bool passed = false;
    const auto report = qScopeGuard([&] {
        if (passed) return;
        for (const auto &row : queue.rows()) {
            const auto video = row.toMap();
            qCritical().noquote() << "  " << video["name"].toString() << video["state"].toString() << video["note"].toString() << saved(video["file"].toString());
        }
    });
    const auto leftovers = [] { return QDir(QDir::tempPath()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot); };
    const auto forget = [&](const QString &video) { return PlaybackStore().save(video, {}); };
    SubtitleQueue::Choice choice;
    choice.target = "es";

    // An early guess would jump around. The usual time for a video helps from the second one on.
    CHECK(SubtitleQueue::remaining(5, .5, 0, 3) < 0 && SubtitleQueue::remaining(60, .01, 0, 3) < 0);
    CHECK(SubtitleQueue::remaining(60, .5, 0, 2) == 300 && SubtitleQueue::remaining(10, .01, 100, 1) == 190);
    CHECK(SubtitleQueue::remaining(150, .01, 100, 1) == 100);

    // Nothing is downloaded without asking.
    qputenv("PLAYER_TEST_CREATE", "normal");
    queue.add({japanese}, choice);
    CHECK(until([&] { return !queue.paused().isEmpty(); }) && !downloads && item(japanese).state == State::Waiting && queue.active());

    // Each video gets what it needs, and one that can't be used doesn't stop the rest. Playback goes before the work.
    const auto priority = dir.filePath("priority");
    qputenv("PLAYER_TEST_PRIORITY", QFile::encodeName(priority));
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
    CHECK(readFile(priority) == "low");
    qunsetenv("PLAYER_TEST_PRIORITY");
    CHECK(queue.failed() && queue.summary() == "3 ready · 2 didn’t work · 1 skipped");
    CHECK(queue.outcome() == "3 videos now have Spanish subtitles. 2 didn’t work. 1 skipped.");
    // The copies next to the videos are optional, and never replace a file.
    CHECK(queue.unsaved());
    queue.saveBeside();
    CHECK(!queue.unsaved() && item(japanese).note.isEmpty());
    for (const auto &video : {japanese, english, unlabeled}) {
        const auto copy = item(video).result.path;
        CHECK(QFileInfo(copy).absolutePath() == QFileInfo(video).absolutePath() && PlaybackStore().load(video).externalSubtitles.contains(copy));
        CHECK(QFile::remove(copy) && forget(video));
    }
    QDir(dir.filePath("transcriptions")).removeRecursively();
    queue.add({japanese, english, unlabeled}, choice);
    CHECK(until(done) && queue.outcome().startsWith("3 videos") && queue.unsaved());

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
        setup.programs.detector = [&] { return installed ? testDetector() : nullptr; };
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

    // Several videos at once: what each one's subtitles would be made from, before anything starts.
    {
        for (const auto &video : {japanese, english, spanish, gone, unlabeled, path("Tides 7.mkv"), path("Tides 8.mkv")}) CHECK(forget(video));
        QDir(dir.filePath("transcriptions")).removeRecursively();
        bool installed = false;
        QString other;
        const auto detector = [&] { return installed ? testDetector() : nullptr; };
        setup.programs.detector = detector;
        SubtitleQueue list(speech, translators, turn, setup);
        SubtitleBatch batch(list, speech, translators, detector, [&](const QString &video) { return video == other ? QString() : QString("Tides"); },
                            [] { return 1LL << 40; });
        const auto read = [&] { return until([&] { return !batch.reading(); }); };
        const auto made = [&](int video) { return batch.rows().value(video).toMap()["made"].toString(); };
        const auto choices = [&](int video) { return batch.rows().value(video).toMap()["choices"].toStringList(); };
        CHECK(!batch.available() && !batch.count());
        // In the order of the episodes, and each one once.
        batch.open({broken, gone, spanish, japanese, english, japanese});
        CHECK(batch.available() && batch.reading() && !batch.count() && read() && batch.rows().size() == 5);
        CHECK(batch.title() == "Tides · 5 videos" && batch.count() == 3 && batch.target() == "es" && batch.source().isEmpty());
        CHECK(batch.summary() == "1 from subtitles · 2 from audio · 1 already in Spanish · 1 left out");
        CHECK(made(1).contains("English") && made(2) == "Already in Spanish · Skipped" && made(4) == "Can’t be read");
        CHECK(batch.leftOut()["title"] == "1 video is left out" && batch.leftOut()["text"].toString().startsWith("Tides 6: "));
        CHECK(batch.issue().isEmpty() && batch.transcribes() && !batch.asksLanguage() && batch.missing()["ids"].toStringList().isEmpty() && !batch.unread());
        // Another show among them.
        other = gone;
        CHECK(batch.title() == "5 videos");
        // Every choice in the form is for all of them.
        batch.setTarget("en");
        CHECK(made(1) == "Already in English · Skipped" && made(2).contains("Spanish") && batch.count() == 3);
        batch.setTarget("es");
        batch.setSource("en");
        CHECK(batch.count() == 1 && !batch.transcribes() && made(0) == "No English subtitles · Skipped" && batch.leftOut()["title"] == "4 videos are left out");
        // The language to translate from can't be the one to translate into.
        batch.setTarget("en");
        CHECK(batch.source().isEmpty() && batch.count() == 3);
        batch.setTarget("es");
        batch.setSource("audio");
        CHECK(batch.count() == 4 && batch.asksLanguage() && batch.language() == "auto");
        batch.setLanguage("ja");
        CHECK(made(0) == "Audio · Japanese" && batch.plan().contains("Japanese"));
        batch.setSource("");
        CHECK(batch.language() == "auto" && batch.count() == 3);
        // One video can be different: skipped ones come back, and others stay out.
        const auto audio = [&](int video) {
            for (const auto &entry : choices(video)) if (entry.contains("Audio") || entry.contains("audio")) return int(choices(video).indexOf(entry));
            return -1;
        };
        CHECK(audio(2) > 0);
        batch.choose(2, audio(2));
        CHECK(batch.count() == 4 && batch.rows()[2].toMap()["choice"] == audio(2) && !made(2).contains("Skipped"));
        batch.choose(0, int(choices(0).size()) - 1);
        CHECK(batch.count() == 3 && made(0) == "Left out" && batch.leftOut()["title"] == "1 video is left out");
        batch.choose(0, 0);
        batch.choose(3, int(choices(3).size()) - 1);
        CHECK(batch.count() == 3 && !made(0).isEmpty() && made(0) != "Left out");
        // The queue does what the list said.
        int started = 0;
        QObject::connect(&batch, &SubtitleBatch::started, &app, [&] { ++started; });
        batch.start();
        CHECK(started == 1 && list.items().size() == 3 && until([&] { return !list.active(); }));
        CHECK(list.outcome() == "3 videos now have Spanish subtitles." && saved(japanese).size() == 2 && saved(gone).isEmpty());
        CHECK(saved(english) == QStringList{"Spanish · Translated from English"});
        CHECK(saved(spanish) == QStringList({"Japanese · Transcribed", "Spanish · Translated from Japanese"}));
        // All of them done already.
        batch.open({japanese, english});
        CHECK(read() && !batch.count() && batch.issue() == "All of these videos already have Spanish subtitles." && batch.leftOut().isEmpty());

        // Subtitles without a language: the audio, unless the detector can tell when it's their turn.
        batch.open({path("Tides 7.mkv"), path("Tides 8.mkv")});
        CHECK(read() && batch.count() == 2 && batch.unread() && batch.transcribes());
        installed = true;
        batch.identify();
        CHECK(until([&] { return !batch.unread(); }) && batch.count() == 2 && batch.summary() == "2 to check first");
        batch.start();
        CHECK(until([&] { return !list.active(); }) && list.items().size() == 2);
        CHECK(saved(path("Tides 7.mkv")) == QStringList{"Spanish · Translated from English"} && saved(path("Tides 8.mkv")).isEmpty());
        CHECK(list.outcome() == "1 video now has Spanish subtitles. 1 skipped.");
        // Closing the form while it's still looking.
        batch.open({japanese, english});
        batch.clear();
        CHECK(!batch.available() && !batch.reading() && !batch.count());
    }

    // A video that was played after its record was loaded keeps its place when new subtitles are saved with it.
    {
        CHECK(forget(japanese));
        const PlaybackStore store;
        const auto loaded = store.load(japanese);
        auto played = loaded;
        played.updateProgress(1.5, 10);
        GeneratedSubtitle track;
        track.id = "anew";
        track.source = "video";
        track.language = "es";
        track.path = track.cache = dir.filePath("anew.srt");
        track.sha = QByteArray(32, 'x');
        CHECK(store.save(japanese, played) && SubtitleQueue::store(japanese, track, loaded));
        CHECK(store.load(japanese).resumePosition() == 1.5 && store.load(japanese).generatedSubtitles().contains("anew"));
    }

    // Someone leaves a video while its subtitles are made, and the job goes on without it.
    {
        const auto listening = dir.filePath("listening"), translating = dir.filePath("translating"), log = dir.filePath("log");
        qputenv("PLAYER_TEST_GATE", QFile::encodeName(listening));
        qputenv("PLAYER_TEST_TRANSLATE_GATE", QFile::encodeName(translating));
        qputenv("PLAYER_TEST_LOG", QFile::encodeName(log));
        const auto reset = [&] {
            for (const auto &file : {listening, translating, log}) QFile::remove(file);
            for (const auto &video : {japanese, english, gone, unlabeled}) if (!forget(video)) return false;
            QDir(dir.filePath("transcriptions")).removeRecursively();
            return true;
        };
        // The open video, as playback has it.
        QString video;
        PlaybackRecord watched;
        VideoTracks tracks;
        QStringList loaded;
        bool answers = true;
        std::unique_ptr<SubtitleWork> mine;
        const auto load = [&](const GeneratedSubtitle &track, bool select, const auto &done) {
            if (!answers) return;
            loaded << track.title() + (select ? " on" : "");
            watched.rememberGenerated(track);
            tracks.add(track.path, video, watched);
            mine->show(video, tracks);
            done(true);
        };
        mine = std::make_unique<SubtitleWork>(speech, translators, setup.programs, SubtitleWork::Owner{&watched, load, &turn});
        SubtitleQueue list(speech, translators, turn, setup);
        const auto leave = [&] {
            CHECK(PlaybackStore().save(video, watched));
            list.takeOver(mine, video, tracks);
            mine->clear();
            video.clear();
            return 0;
        };
        const auto enter = [&](const QString &file, const QString &language = "jpn") {
            mine->clear();
            video = file;
            watched = PlaybackStore().load(file);
            tracks = {};
            tracks.hasVideo = true;
            tracks.duration = 2;
            tracks.audio = {QVariantMap{{"trackId", 1}, {"stream", 1}, {"external", QString()}, {"lang", language}, {"selected", true},
                                        {"key", PlaybackStore::trackKey(true, 1, 1, "pcm_s16le", {}, language)}}};
            for (const auto &track : watched.generatedSubtitles()) tracks.add(track.path, file, watched);
            mine->show(file, tracks);
            list.giveBack(mine, file, tracks);
        };
        const auto wait = [&](auto condition) {
            return waitUntil(condition, {&list, &mine->creation, &mine->transcription, &mine->translation, &speech, &translators});
        };
        const auto order = [&] {
            QStringList rows;
            for (const auto &row : list.rows()) rows << row.toMap()["name"].toString().last(1) + " " + row.toMap()["state"].toString();
            return rows.join(", ");
        };
        const auto idle = [&] { return !list.active() && !mine->creation.busy(); };
        const QStringList both{"Japanese · Transcribed", "Spanish · Translated from Japanese"};

        // While it transcribes or translates, and with a spoken language that nobody knows yet. Nothing starts over.
        for (const auto &stage : {"transcribe", "listen", "translate"}) {
            CHECK(reset());
            list.clear();
            loaded.clear();
            const bool translates = stage == QByteArray("translate"), unknown = stage == QByteArray("listen");
            const auto file = unknown ? unlabeled : japanese;
            enter(file, unknown ? "und" : "jpn");
            if (translates) CHECK(writeFile(listening, "go"));
            mine->creation.start();
            CHECK(wait([&] { return translates ? mine->creation.stage() == "Step 2 of 2" && mine->translation.progress() > 0 : mine->transcription.progress() > 0; }));
            const auto progress = mine->creation.overall();
            CHECK(leave() == 0 && !mine->creation.busy() && !mine->creation.available());
            CHECK(order() == (unknown ? "5 working" : "1 working") && list.work().busy() && list.progress() == progress && list.paused().isEmpty());
            // Another video opens and closes, which doesn't matter to the job.
            enter(english, "eng");
            CHECK(mine->creation.available() && !mine->creation.busy() && leave() == 0 && order() == (unknown ? "5 working" : "1 working"));
            CHECK(writeFile(listening, "go") && writeFile(translating, "go") && wait(idle));
            CHECK(order() == (unknown ? "5 ready" : "1 ready") && saved(file) == (unknown ? QStringList{"Spanish · Transcribed"} : both));
            CHECK(list.outcome() == "1 video now has Spanish subtitles." && readFile(log) == (unknown ? "w" : "wt"));
            CHECK(loaded == (translates ? QStringList{both[0]} : QStringList{}) && wait([&] { return leftovers().isEmpty(); }));
        }

        // People speak Spanish in it too, and the job is at those parts when someone leaves. What the question says about it
        // never goes back, neither there nor in the queue, whether everything is translated then or only those parts.
        for (const bool rest : {false, true}) for (const bool returns : {false, true}) {
            CHECK(reset());
            list.clear();
            loaded.clear();
            qputenv("PLAYER_TEST_CREATE", "mixed");
            enter(japanese);
            if (rest) mine->creation.setTarget("ja");
            mine->creation.setSource("audio");
            double furthest = -1;
            bool back = false;
            QStringList steps;
            const auto follow = [&](const SubtitleCreation &creation) {
                if (!creation.busy()) return;
                if (steps.isEmpty() || steps.last() != creation.activity()) steps << creation.activity();
                back |= creation.overall() < furthest;
                furthest = creation.overall();
            };
            QObject watcher;
            QObject::connect(&mine->creation, &SubtitleCreation::changed, &watcher, [&, creation = &mine->creation] { follow(*creation); });
            QObject::connect(&list.work(), &SubtitleCreation::changed, &watcher, [&, creation = &list.work()] { follow(*creation); });
            mine->creation.start();
            CHECK(wait([&] { return mine->creation.activity() == "Transcribing the Spanish parts…"; }));
            const auto progress = mine->creation.overall();
            CHECK(qAbs(progress - (rest ? .83 : .43)) < .001 && mine->creation.timeLeft().isEmpty());
            CHECK(leave() == 0 && order() == "1 working" && list.progress() == progress && list.work().activity() == steps.last());
            if (returns) {
                enter(japanese);
                CHECK(mine->creation.busy() && mine->creation.overall() == progress && !list.active());
            }
            CHECK(writeFile(listening, "go") && writeFile(translating, "go") && wait(idle));
            CHECK(!back && furthest > (rest ? .9 : .5) && steps.contains("Separating speakers…") && steps.last().startsWith("Translating"));
            CHECK(readFile(log) == "wt" && (returns ? list.items().isEmpty() : order() == "1 ready"));
            // An open video saves what it has when it closes.
            CHECK(!returns || leave() == 0);
            CHECK(saved(japanese) == QStringList({"Japanese and Spanish · Transcribed",
                                                  rest ? "Japanese · Translated from Spanish" : "Spanish · Translated from Japanese"}));
        }
        qputenv("PLAYER_TEST_CREATE", "normal");

        // Someone comes back before it's done. The video has its job again, and switches to the subtitles as it always does.
        for (const auto &stage : {"transcribe", "translate", "between"}) {
            CHECK(reset());
            list.clear();
            loaded.clear();
            enter(japanese);
            mine->creation.start();
            CHECK(wait([&] { return mine->transcription.progress() > 0; }) && leave() == 0);
            if (stage != QByteArray("transcribe")) {
                CHECK(writeFile(listening, "go") && wait([&] { return list.work().stage() == "Step 2 of 2" && list.progress() > .5; }));
                CHECK(saved(japanese) == QStringList{both[0]});
            }
            if (stage == QByteArray("between")) {
                // The player hasn't loaded what's ready yet, so the job waits for that.
                video = japanese;
                CHECK(mine->creation.sources().isEmpty());
                auto early = tracks;
                early.subtitles.clear();
                list.giveBack(mine, japanese, early);
                CHECK(order() == "1 working" && !mine->creation.busy());
            }
            const auto progress = list.progress();
            enter(japanese);
            CHECK(mine->creation.busy() && mine->creation.overall() == progress && list.items().isEmpty() && !list.active() && !list.work().busy());
            CHECK(writeFile(listening, "go") && writeFile(translating, "go") && wait(idle));
            CHECK(readFile(log) == "wt" && loaded.last() == both[1] + " on" && loaded.size() == (stage == QByteArray("transcribe") ? 2 : 1));
            CHECK(list.items().isEmpty() && mine->creation.error().isEmpty() && mine->translation.resultTitle() == both[1]);
        }
        // Another audio track doesn't stop it. It goes on without the video then.
        CHECK(reset());
        loaded.clear();
        enter(japanese);
        mine->creation.start();
        CHECK(wait([&] { return mine->transcription.progress() > 0; }) && leave() == 0);
        enter(japanese, "eng");
        CHECK(!mine->creation.busy() && order() == "1 working");
        CHECK(writeFile(listening, "go") && writeFile(translating, "go") && wait(idle) && order() == "1 ready" && saved(japanese) == both);
        list.clear();
        // Subtitles that were chosen meanwhile stay on, even if someone leaves and comes back.
        CHECK(reset());
        loaded.clear();
        enter(japanese);
        mine->creation.start();
        CHECK(wait([&] { return mine->transcription.progress() > 0; }));
        mine->creation.subtitleChosen();
        CHECK(leave() == 0);
        enter(japanese);
        CHECK(writeFile(listening, "go") && writeFile(translating, "go") && wait(idle) && loaded == both);
        // Also when the job was still waiting then, and has started or not by the time they're back.
        for (const bool started : {false, true}) {
            CHECK(reset() && turn.take(&app));
            loaded.clear();
            enter(japanese);
            mine->creation.start();
            mine->creation.subtitleChosen();
            CHECK(leave() == 0 && list.items().size() == 1);
            if (started) turn.leave(&app);
            CHECK(!started || wait([&] { return list.progress() > 0; }));
            enter(japanese);
            CHECK(mine->creation.busy() && list.items().isEmpty());
            if (!started) turn.leave(&app);
            CHECK(writeFile(listening, "go") && writeFile(translating, "go") && wait(idle) && loaded == both);
        }

        // A job that waits for its turn goes before the videos in the list, and each one keeps its place.
        CHECK(reset());
        list.add({gone, unlabeled}, choice);
        CHECK(wait([&] { return list.progress() > 0; }));
        enter(japanese);
        mine->creation.start();
        CHECK(mine->creation.waiting() && leave() == 0 && order() == "4 working, 1 waiting, 5 waiting");
        enter(english, "jpn");
        mine->creation.setSource("audio");
        mine->creation.start();
        CHECK(mine->creation.waiting() && leave() == 0 && order() == "4 working, 2 waiting, 1 waiting, 5 waiting");
        // Back in the video, it waits there again.
        enter(japanese);
        CHECK(mine->creation.waiting() && order() == "4 working, 2 waiting, 5 waiting" && leave() == 0);
        CHECK(order() == "4 working, 1 waiting, 2 waiting, 5 waiting");
        CHECK(writeFile(listening, "go") && writeFile(translating, "go") && wait(idle));
        CHECK(order() == "4 ready, 1 ready, 2 ready, 5 ready" && saved(japanese) == both && saved(english) == both);
        // The first video's job still runs when someone leaves the second one.
        CHECK(reset());
        list.clear();
        enter(japanese);
        mine->creation.start();
        CHECK(wait([&] { return mine->transcription.progress() > 0; }) && leave() == 0);
        enter(gone);
        mine->creation.start();
        CHECK(mine->creation.waiting() && leave() == 0 && order() == "1 working, 4 waiting");
        CHECK(writeFile(listening, "go") && writeFile(translating, "go") && wait(idle) && order() == "1 ready, 4 ready" && readFile(log) == "wtwt");

        // Its turn has just come, and the list is still reading the video.
        CHECK(reset() && turn.take(&app));
        list.clear();
        enter(japanese);
        mine->creation.start();
        CHECK(mine->creation.waiting() && leave() == 0 && order() == "1 waiting");
        turn.leave(&app);
        CHECK(wait([&] { return order() == "1 working"; }) && !list.work().busy());
        enter(japanese);
        CHECK(mine->creation.busy() && !mine->creation.waiting() && list.items().isEmpty());
        CHECK(writeFile(listening, "go") && writeFile(translating, "go") && wait(idle) && readFile(log) == "wt" && loaded.last() == both[1] + " on");

        // The subtitles are ready, but the drive hasn't answered yet, so they aren't saved. The video that's back gets them.
        CHECK(reset());
        loaded.clear();
        enter(japanese);
        mine->creation.setTarget("ja");
        mine->creation.start();
        CHECK(wait([&] { return mine->transcription.progress() > 0; }) && leave() == 0);
        {
            std::atomic<int> questions = 0;
            QSemaphore answer;
            DriveQuestion::patience = 0;
            DriveQuestion::asking = [&] { ++questions; answer.acquire(); };
            CHECK(writeFile(listening, "go") && wait([&] { return questions == 1; }));
            answer.release();
            CHECK(wait([&] { return questions == 2; }));
            answer.release();
            CHECK(wait([&] { return questions == 3; }) && order() == "1 working" && saved(japanese).isEmpty());
            enter(japanese);
            CHECK(loaded == QStringList{both[0]} && list.items().isEmpty());
            answer.release(10);
            CHECK(wait(idle) && wait([&, turns = 0]() mutable { return ++turns > 20; }) && saved(japanese).isEmpty());
            // They're switched on once it's clear that no translation follows.
            CHECK(mine->creation.error().isEmpty() && mine->transcription.resultTitle() == both[0] && loaded.last() == both[0] + " on");
            DriveQuestion::asking = {};
            DriveQuestion::patience = 10000;
        }

        // During a download, which someone has agreed to.
        // Without another model that would do.
        speech.remove("small");
        for (const bool returns : {false, true}) {
            CHECK(reset() && writeFile(listening, "go") && writeFile(translating, "go"));
            list.clear();
            speech.remove("turbo");
            downloads = 0;
            slow = true;
            enter(japanese);
            mine->creation.start({"turbo"});
            CHECK(wait([&] { return held != nullptr; }) && leave() == 0 && order() == "1 working" && list.progress() < 0 && !list.status().isEmpty());
            if (returns) enter(japanese);
            CHECK(mine->creation.busy() == returns);
            slow = false;
            send(std::exchange(held, nullptr));
            CHECK(wait(idle) && downloads == 1 && saved(returns ? gone : japanese) == (returns ? QStringList{} : both) && order() == (returns ? "" : "1 ready"));
        }

        // The list can be making other subtitles for the same video already. These come after them.
        CHECK(reset());
        list.clear();
        list.add({japanese}, choice);
        CHECK(wait([&] { return list.progress() > 0; }));
        enter(japanese);
        mine->creation.setTarget("ja");
        mine->creation.start();
        CHECK(mine->creation.waiting() && leave() == 0 && order() == "1 working");
        CHECK(writeFile(listening, "go") && writeFile(translating, "go") && wait(idle) && order() == "1 ready");
        CHECK(list.items().first().result.title() == both[0] && saved(japanese) == both);

        // The player hasn't said yet whether it could load what's ready. That's then saved with the video.
        CHECK(reset() && writeFile(listening, "go") && writeFile(translating, "go"));
        list.clear();
        enter(japanese);
        mine->creation.setTarget("ja");
        answers = false;
        mine->creation.start();
        CHECK(wait([&] { return readFile(log) == "w" && !QDir(dir.filePath("transcriptions")).isEmpty(); }));
        CHECK(wait([&, turns = 0]() mutable { return ++turns > 20; }) && mine->creation.busy() && leave() == 0);
        answers = true;
        CHECK(wait(idle) && order() == "1 ready" && saved(japanese) == QStringList{both[0]});

        // The video was deleted or its drive is gone. The next one still gets its turn, and it can be tried again.
        CHECK(reset());
        list.clear();
        const auto away = path("Tides away.mkv");
        enter(japanese);
        mine->creation.start();
        CHECK(wait([&] { return mine->transcription.progress() > 0; }) && leave() == 0);
        list.add({gone}, choice);
        CHECK(QFile::rename(japanese, away) && writeFile(listening, "go") && writeFile(translating, "go") && wait(idle));
        CHECK(order() == "1 failed, 4 ready" && !list.items().first().note.isEmpty() && QFile::rename(away, japanese));
        list.retry(japanese);
        CHECK(wait(idle) && order() == "1 ready, 4 ready" && saved(japanese) == both);
        // Quitting, or stopping it in the list.
        CHECK(reset());
        list.clear();
        enter(japanese);
        mine->creation.start();
        CHECK(wait([&] { return mine->transcription.progress() > 0; }) && leave() == 0);
        list.stop();
        CHECK(order() == "1 stopped" && idle() && wait([&] { return leftovers().isEmpty(); }) && turn.take(&app));
        turn.leave(&app);
        for (const char *name : {"PLAYER_TEST_GATE", "PLAYER_TEST_TRANSLATE_GATE", "PLAYER_TEST_LOG"}) qunsetenv(name);
    }

    // Results that can't be saved with their video aren't reported as ready.
    CHECK(forget(japanese));
    SubtitleQueue refusing(speech, translators, turn, {[](const auto &...) { return false; }, {}, helper, helper,
        dir.filePath("transcriptions"), dir.filePath("translations")});
    refusing.add({japanese}, choice);
    CHECK(until([&] { return !refusing.active(); }) && refusing.items().first().state == State::Failed && saved(japanese).isEmpty());
    CHECK(until([&] { return leftovers().isEmpty(); }));
    passed = true;
    return 0;
}
