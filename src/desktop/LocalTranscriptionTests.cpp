#include "LocalTranscription.h"
#include "CrashedJob.h"
#include "OtherPrograms.h"
#include "TestWait.h"
#include "TranscriptionLanguage.h"
#include "WhisperProcess.h"
#include "WhisperProtocol.h"
#include <QCoreApplication>
#include <QDebug>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSettings>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QThread>
#include <QTime>
#include <QtEndian>
#include <cstdlib>

#define CHECK(test) do { if (!(test)) { qCritical("Failure at %d: %s", __LINE__, #test); return 1; } } while (0)

namespace {
const QByteArray digest(64, 'b');

// Works until a test takes the marker away, or cancels.
int waitForCancellation() {
    QFile marker(qEnvironmentVariable("PLAYER_TEST_WAIT"));
    CHECK(marker.open(QFile::WriteOnly));
    marker.write(QDir::currentPath().toUtf8());
    marker.close();
    for (int i = 0; i < beyondPatience * 100 && marker.exists(); ++i) QThread::msleep(10);
    return marker.exists(); // Fail if the parent never cancels the helper.
}

// Writes one line per sound, so that a test can check when each one was heard.
int transcribeSounds(const QByteArray &data) {
    const auto stamp = [](int ms) { return QTime::fromMSecsSinceStartOfDay(ms).toString("HH:mm:ss,zzz"); };
    QByteArray srt;
    int from = -1, lines = 0;
    const int frame = 320; // 10 ms
    for (int i = 0; i <= data.size() / frame; ++i) {
        int peak = 0;
        for (int j = i * frame; j < qMin<qsizetype>((i + 1) * frame, data.size()); j += 2)
            peak = qMax(peak, qAbs(int(qFromLittleEndian<qint16>(data.constData() + j))));
        if (peak > 3000 && from < 0) from = i;
        else if (peak <= 3000 && from >= 0) {
            srt += QString("%1\n%2 --> %3\nSound.\n\n").arg(++lines).arg(stamp(from * 10), stamp(i * 10)).toUtf8();
            from = -1;
        }
    }
    QFile result("result.srt");
    CHECK(result.open(QFile::WriteOnly) && result.write(srt) == srt.size());
    std::printf("{\"event\":\"done\",\"language\":\"en\"}\n");
    return 0;
}

int simulateHelper() {
    QFile input;
    CHECK(input.open(stdin, QFile::ReadOnly));
    const auto request = QJsonDocument::fromJson(input.readAll()).object();
    const bool detector = request["detector"].toBool();
    // Fails on the GPU and works on the processor. The file lists where each try ran.
    if (const auto tries = qEnvironmentVariable("PLAYER_TEST_GPU"); !tries.isEmpty() && request["action"] == "transcribe") {
        QFile list(tries);
        CHECK(list.open(QFile::Append) && list.write(request["cpu"].toBool() ? "cpu " : "gpu ") == 4);
        list.close();
        if (!request["cpu"].toBool()) {
            std::printf("{\"event\":\"ready\",\"backend\":\"%s\",\"family\":\"base\"}\n", WhisperProtocol::gpu);
            std::fflush(stdout);
            std::_Exit(1);
        }
    }
    // How a job on the GPU goes wrong, for WhisperProcess alone. On the processor it works.
    if (const auto mode = qgetenv("PLAYER_TEST_GPU_MODE"); !mode.isEmpty()) {
        const bool cpu = request["cpu"].toBool();
        // A driver that stops answering, before the helper is ready. Checking a model never uses
        // the GPU, but a large one on a slow drive takes a while too.
        if (mode == "stall" && !cpu && request["action"] == "probe") QThread::msleep(1500);
        else if (mode == "stall" && !cpu) {
            QThread::sleep(beyondPatience);
            return 1;
        }
        // The GPU couldn't load the model, so the helper went on with the processor.
        std::printf("{\"event\":\"ready\",\"backend\":\"cpu\",\"family\":\"base\"%s}\n",
                    mode == "fallback" && !cpu ? ",\"fallback\":true" : "");
        std::printf("{\"event\":\"done\",\"language\":\"ja\",\"others\":[]}\n");
        return 0;
    }
    std::printf("{\"event\":\"ready\",\"backend\":\"cpu\",\"family\":\"%s\"}\n", detector ? "silero" : "base");
    if (request["action"] == "probe") {
        const auto verified = detector ? request["digest"].toString().toLatin1() : digest;
        std::printf("{\"event\":\"done\",\"digest\":\"%s\"}\n", verified.constData());
        return 0;
    }
    QFile pcm("audio.pcm");
    CHECK(pcm.open(QFile::ReadOnly));
    CHECK(pcm.size() >= 31990);
    if (qEnvironmentVariable("PLAYER_QT_TRANSCRIPTION_TEST") == "fixture") {
        std::printf("{\"event\":\"progress\",\"pass\":1,\"percent\":20}\n");
        const bool several = request["several"].toBool();
        if (several) std::printf("{\"event\":\"part\",\"language\":\"es\",\"percent\":40}\n");
        std::fflush(stdout);
        if (qEnvironmentVariableIsSet("PLAYER_TEST_WAIT") && waitForCancellation()) return 1;
        if (request["enhanced"].toBool())
            std::printf("{\"event\":\"progress\",\"pass\":2,\"percent\":100}\n");
        QFile result("result.srt");
        CHECK(result.open(QFile::WriteOnly));
        result.write("1\n00:00:01,000 --> 00:00:03,000\nA generated line.\n\n"
                     "2\n00:00:05,000 --> 00:00:08,000\nAnother line.\n\n");
        result.close();
        QFile languages("languages.json");
        CHECK(!several || (languages.open(QFile::WriteOnly) && languages.write("[[5000,8000,\"es\"]]") > 0));
        std::printf("{\"event\":\"done\",\"language\":\"en\",\"others\":[%s]}\n", several ? "\"es\"" : "");
        return 0;
    }
    if (qEnvironmentVariableIsSet("PLAYER_TEST_SOUNDS")) return transcribeSounds(pcm.readAll());
    const auto data = pcm.read(32000);
    // A half second of silence then the selected channel. The first stream
    // would have a different value and no leading silence.
    CHECK(qAbs(qFromLittleEndian<qint16>(data.constData() + 8000)) <= 1);
    CHECK(qAbs(qFromLittleEndian<qint16>(data.constData() + 24000) - 8192) < 10);
    CHECK(request["digest"] == QString::fromLatin1(digest));
    CHECK(request["language"] == qEnvironmentVariable("PLAYER_TEST_LANGUAGE"));
    std::printf("{\"event\":\"progress\",\"pass\":1,\"percent\":12}\n");
    const auto parts = qgetenv("PLAYER_TEST_PARTS");
    // Only someone who doesn't insist on a language gets several.
    CHECK(request["several"].toBool() == (!parts.isEmpty() || request["language"] == "auto"));
    if (!parts.isEmpty()) {
        std::printf("{\"event\":\"checking\",\"percent\":60}\n");
        std::fflush(stdout);
        QThread::msleep(100);
        std::printf("{\"event\":\"part\",\"language\":\"es\",\"percent\":40}\n");
    }
    std::fflush(stdout);
    if (qEnvironmentVariableIsSet("PLAYER_TEST_WAIT")) return waitForCancellation();
    if (qEnvironmentVariable("PLAYER_TEST_EXIT") == "1") return 1;
    QFile srt("result.srt");
    CHECK(srt.open(QFile::WriteOnly));
    srt.write("1\n00:00:00,500 --> 00:00:01,000\nTest.\n\n");
    srt.close();
    QFile languages("languages.json");
    CHECK(parts.isEmpty() || (languages.open(QFile::WriteOnly) && languages.write(parts) == parts.size()));
    languages.close();
    if (qEnvironmentVariable("PLAYER_TEST_EXIT") == "late") {
        std::printf("{\"event\":\"error\",\"reason\":\"write\"}\n");
        return 1;
    }
    std::printf("{\"event\":\"done\",\"language\":\"ja\",\"others\":[\"es\",\"fr\"]}\n");
    return 0;
}
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    if (qEnvironmentVariableIsSet("PLAYER_TEST_WHISPER") || qEnvironmentVariable("PLAYER_QT_TRANSCRIPTION_TEST") == "fixture")
        return simulateHelper();
    // Answers come at once here. DriveChecks.inc has the late ones.
    DriveQuestion::patience = 10000;
    using namespace TranscriptionLanguage;
    CHECK(tag("jpn") == "ja" && tag("en-US") == "en" && tag("chi") == "zh" && tag("spa") == "es");
    CHECK(tag("und").isEmpty() && tag("en/ja").isEmpty());
    CHECK(decide({{"ja", .91f}, {"ja", .84f}, {"ja", .95f}}).certain);
    // Scenes can be in different languages. Player starts with the likeliest one.
    CHECK(decide({{"ja", .81f}, {"en", .91f}}).certain && decide({{"ja", .81f}, {"en", .91f}}).likely == "en");
    CHECK(decide({{"en", .99f}, {"ja", .7f}, {"ja", .8f}}).certain && decide({{"en", .99f}, {"ja", .7f}, {"ja", .8f}}).likely == "ja");
    CHECK(!decide({{"ja", .5f}, {"en", .4f}, {"ko", .59f}}).certain && decide({{"ja", .5f}, {"en", .4f}, {"ko", .59f}}).likely == "ko");
    CHECK(!decide({}).certain);
    CHECK(!decide({{"ja", .28f}}).certain);
    CHECK(decide({{"es", .91f}}).certain);
    CHECK(positions(60 * 23).first() >= 120 && positions(60 * 23).contains(300) && positions(60 * 23).contains(720));
    CHECK(positions(8) == QList<int>{0});
    QTemporaryDir dir;
    CHECK(dir.isValid());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path());
    QCoreApplication::setOrganizationName("test");
    const auto video = dir.filePath("video with spaces.mkv");
    CHECK(QProcess::execute("ffmpeg", {"-nostdin", "-v", "error", "-f", "lavfi", "-i",
        "color=black:s=64x64:r=2:d=2", "-f", "lavfi", "-i", "aevalsrc=0.125:s=16000:d=2",
        "-itsoffset", "0.5", "-f", "lavfi", "-i", "aevalsrc=0.25:s=16000:d=1.5",
        "-map", "0:v", "-map", "1:a", "-map", "2:a", "-c:v", "ffv1", "-c:a", "pcm_s16le", video}) == 0);
    QNetworkAccessManager network;
    qputenv("PLAYER_TEST_WHISPER", "1");
    const auto helper = app.applicationFilePath();
    QTcpServer server;
    CHECK(server.listen(QHostAddress::LocalHost, 0));
    auto catalog = ModelCatalog::speech();
    auto &detector = catalog.models.last();
    CHECK(detector.id == "silero");
    detector.url = QUrl(QString("http://127.0.0.1:%1/detector").arg(server.serverPort()));
    detector.bytes = 4;
    detector.sha = QCryptographicHash::hash("test", QCryptographicHash::Sha256).toHex();
    QObject::connect(&server, &QTcpServer::newConnection, &app, [&] {
        auto *client = server.nextPendingConnection();
        QObject::connect(client, &QTcpSocket::readyRead, client, [client] {
            client->readAll();
            client->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: 4\r\n\r\ntest");
            client->disconnectFromHost();
        });
    });
    TranscriptionModels models(network, dir.filePath("models"), helper, catalog);
    const auto weights = dir.filePath("fake.bin");
    QFile model(weights);
    CHECK(model.open(QFile::WriteOnly) && model.write("test") == 4);
    model.close();
    models.link("base", QUrl::fromLocalFile(weights));
    QList<const QObject *> jobs{&models};
    const auto until = [&](auto condition) { return waitUntil(condition, jobs); };
    CHECK(until([&] { return !models.busy(); }));
    CHECK(models.resolve("base").path == weights);
    PlaybackRecord record;
    bool selected = false;
    auto attach = [&](const GeneratedSubtitle &result, bool select, const auto &done) {
        record.rememberGenerated(result);
        selected = select;
        done(true);
    };
    LocalTranscription task(models, record, attach, helper, dir.filePath("cache"));
    jobs << &task;
    const QVariantMap english{{"trackId", 1}, {"stream", 1}, {"lang", "eng"}, {"selected", true}};
    QVariantMap japanese{{"trackId", 7}, {"stream", 2}, {"lang", "jpn"}, {"selected", true}, {"label", "Japanese"}};
    int successes = 0;
    QObject::connect(&task, &LocalTranscription::generated, &app, [&] { ++successes; });
    const auto idle = [&] { return !task.busy(); };
    task.setSource(video, true, 2, {});
    CHECK(!task.available());
    task.setSource(video, true, 2, {english, japanese});
    CHECK(!task.available());
    task.setSource(video, true, 2, {japanese});
    CHECK(task.available() && task.track() == "Japanese");
    CHECK(task.languageIssue("turbo", "yue").isEmpty() && task.languageIssue("large", "yue").isEmpty());
    CHECK(task.languageIssue("base", "zh").isEmpty());
    task.start("small", false, "yue");
    CHECK(idle() && !models.busy() && task.error().contains("Cantonese"));
    auto cantonese = japanese;
    cantonese["lang"] = "yue";
    task.setSource(video, true, 2, {cantonese});
    task.start("base", false, "yue");
    CHECK(idle() && !models.busy() && task.error().contains("Cantonese"));
    task.setSource(video, true, 2, {japanese});
    qputenv("PLAYER_TEST_LANGUAGE", "ja");
    if (willCrash()) {
        task.start("base", false, "ja");
        CHECK(crashDuringJob());
    }
    CHECK(removedAfterCrash(dir.filePath("crash"), "player-speech-"));
    task.start("base", false, "ja");
    task.cancel(); // During extraction or child start.
    CHECK(idle() && !successes);
    task.setSource(video, true, 200000, {japanese});
    task.start("base", false, "ja");
    CHECK(idle() && !task.error().isEmpty() && !successes);
    task.setSource(video, true, 2, {japanese});
    const auto marker = dir.filePath("running");
    qputenv("PLAYER_TEST_WAIT", marker.toUtf8());
    for (int i = 0; i < 3; ++i) {
        task.setSource(video, true, 2, {japanese});
        task.start("base", false, "ja");
        CHECK(until([&] { return QFileInfo(marker).size() > 0; }) && task.busy());
        QFile proof(marker);
        CHECK(proof.open(QFile::ReadOnly));
        const auto staged = QString::fromUtf8(proof.readAll());
        CHECK(QFileInfo(staged).isDir());
        // The helper may not have closed it yet, and Windows keeps open files.
        CHECK(until([&] { return proof.remove() || !proof.exists(); }));
        if (i == 0) task.cancel();
        if (i == 1) task.setSource(video, true, 2, {english});
        if (i == 2) task.clear();
        CHECK(idle() && successes == 0);
        // The files go once the helper has ended.
        CHECK(until([&] { return !QFileInfo::exists(staged); }));
    }
    qunsetenv("PLAYER_TEST_WAIT");
    qputenv("PLAYER_TEST_EXIT", "1");
    task.setSource(video, true, 2, {japanese});
    task.start("base", false, "ja");
    CHECK(until(idle) && !task.error().isEmpty() && !successes);
    qunsetenv("PLAYER_TEST_EXIT");
    japanese["lang"] = "eng";
    task.setSource(video, true, 2, {japanese});
#ifdef PLAYER_GGML_VULKAN
    // A job that fails on the GPU runs once more on the processor.
    const auto tries = dir.filePath("tries");
    qputenv("PLAYER_TEST_GPU", tries.toUtf8());
    // The time it took doesn't count for the time left.
    QList<double> wasted;
    QObject::connect(&task, &LocalTranscription::retried, [&](double seconds) { wasted << seconds; });
#endif
    task.start("base", false, "ja");
    CHECK(until(idle) && task.error().isEmpty() && successes == 1 && selected);
#ifdef PLAYER_GGML_VULKAN
    QFile triesFile(tries);
    CHECK(triesFile.open(QFile::ReadOnly) && triesFile.readAll() == "gpu cpu ");
    CHECK(wasted.size() == 1 && wasted[0] >= 0);
    qunsetenv("PLAYER_TEST_GPU");
#endif
    const auto cached = task.resultPath();
    CHECK(QFile::exists(cached) && !task.saved());
    qputenv("PLAYER_TEST_EXIT", "1");
    task.start("base", false, "ja");
    CHECK(idle() && task.resultPath() == cached && successes == 2);
    const auto collision = dir.filePath("video with spaces.Transcribed.ja.srt");
    QFile original(collision);
    CHECK(original.open(QFile::WriteOnly) && original.write("other") == 5);
    original.close();
    task.saveTo(QUrl::fromLocalFile(dir.filePath("not a directory")));
    CHECK(!task.error().isEmpty() && task.resultPath() == cached && QFile::exists(cached));
    task.saveBeside();
    CHECK(task.error().isEmpty() && task.saved() && !selected);
    CHECK(QFileInfo(task.resultPath()).fileName() == "video with spaces.Transcribed (2).ja.srt");
    CHECK(original.open(QFile::ReadOnly) && original.readAll() == "other");
    const auto saved = task.resultPath();
    task.start("base", false, "ja");
    CHECK(idle() && task.resultPath() == saved && successes == 3 && record.externalSubtitles == QStringList{saved});
    qunsetenv("PLAYER_TEST_EXIT");
    const auto audioFile = dir.filePath("external.mkv");
    CHECK(QFile::copy(video, audioFile));
    japanese["external"] = audioFile;
    japanese["stream"] = -1;
    task.setSource(video, true, 2, {japanese});
    CHECK(!task.available());
    japanese["stream"] = 2;
    task.setSource(video, true, 2, {japanese});
    task.start("base", false, "ja");
    task.subtitleChosen();
    CHECK(until(idle) && task.error().isEmpty() && successes == 4 && !selected);
    CHECK(task.resultPath() != cached && !task.saved());
    QFile corrupt(task.resultPath());
    CHECK(corrupt.open(QFile::WriteOnly) && corrupt.write("bad") == 3);
    corrupt.close();
    {
        // Another program has the damaged file open all the time.
        const auto damaged = task.resultPath();
        QFile other(damaged);
        CHECK(other.open(QFile::ReadOnly));
        task.start("base", false, "ja");
        CHECK(task.busy() && until(idle) && task.error().isEmpty() && successes == 5);
        CHECK(QFileInfo(task.resultPath()).size() > 3 && (task.resultPath() != damaged) == openFilesAreHeld);
    }
    japanese["lang"] = "und";
    japanese["external"] = QString();
    task.setSource(video, true, 2, {japanese});
    qputenv("PLAYER_TEST_LANGUAGE", "auto");
    task.start("base", false, "auto");
    CHECK(until(idle) && successes == 6);
    qputenv("PLAYER_TEST_EXIT", "1");
    task.start("base", false, "auto");
    CHECK(idle() && successes == 7);
    task.start("base", false, "es");
    CHECK(task.busy() && until(idle) && successes == 7 && !task.error().isEmpty());

    // Several languages in one video.
    {
        PlaybackRecord mixed;
        LocalTranscription listener(models, mixed, [&](const GeneratedSubtitle &result, bool, const auto &done) { mixed.rememberGenerated(result); done(true); },
                                    helper, dir.filePath("mixed"));
        jobs << &listener;
        QStringList steps;
        double done = -1;
        bool back = false;
        QObject::connect(&listener, &LocalTranscription::changed, &app, [&] {
            if (!listener.status().isEmpty() && !steps.contains(listener.status())) steps << listener.status();
            if (!listener.busy()) { done = -1; return; }
            back |= listener.progress() < done;
            done = listener.progress();
        });
        const auto quiet = [&] { return !listener.busy(); };
        const auto saved = [&] { return QDir(dir.filePath("mixed")).entryList(QDir::Files); };
        const auto create = [&](const QString &language, bool certain) { listener.start("base", false, language, true, certain); };
        japanese["lang"] = "jpn";
        listener.setSource(video, true, 2, {japanese});
        qunsetenv("PLAYER_TEST_EXIT");
        qputenv("PLAYER_TEST_LANGUAGE", "ja");
        qputenv("PLAYER_TEST_PARTS", "[[100,400,\"es\"],[600,800,\"ko\"],[1200,1500,\"es\"],[1,0,\"es\"],[5,9,\"xx\"],7]");
        // Nothing half finished stays, whether someone cancels or the disk is full.
        qputenv("PLAYER_TEST_WAIT", marker.toUtf8());
        create("ja", false);
        CHECK(until([&] { return listener.status().contains("Spanish") && QFileInfo(marker).size() > 0; }));
        listener.cancel();
        CHECK(quiet() && saved().isEmpty() && mixed.generatedSubtitles().isEmpty() && listener.resultPath().isEmpty());
        CHECK(until([&] { return QFile::remove(marker); }));
        qunsetenv("PLAYER_TEST_WAIT");
        qputenv("PLAYER_TEST_EXIT", "late");
        create("ja", false);
        CHECK(until(quiet) && listener.error().contains("disk space") && saved().isEmpty() && mixed.generatedSubtitles().isEmpty());
        qunsetenv("PLAYER_TEST_EXIT");
        steps.clear();
        create("ja", false);
        CHECK(until(quiet) && listener.error().isEmpty() && saved().size() == 1 && !back);
        CHECK(steps.contains("Checking the languages…") && steps.contains("Transcribing the Spanish parts…"));
        // A language that's only in a few lines isn't in the name, and neither is one that isn't there at all.
        CHECK(listener.resultTitle() == "Japanese and Spanish · Transcribed" && listener.resultLanguage() == "ja");
        const auto entry = mixed.generatedSubtitles().first();
        CHECK(entry.languages() == QStringList({"ja", "es", "ko"}) && entry.others == QStringList{"es"} && entry.parts.size() == 3);
        CHECK(entry.parts[1].start == 600 && entry.parts[1].end == 800 && entry.parts[1].language == "ko");
        listener.saveBeside();
        CHECK(QFileInfo(listener.resultPath()).fileName() == "video with spaces.Transcribed (3).ja.srt");
        // Nobody listens again to what was already checked, whatever the label says now.
        const auto first = listener.resultPath();
        qputenv("PLAYER_TEST_EXIT", "1");
        create("ja", false);
        CHECK(quiet() && listener.resultPath() == first && listener.resultTitle() == "Japanese and Spanish · Transcribed");
        create("auto", false);
        CHECK(quiet() && listener.resultPath() == first);
        create("en", false);
        CHECK(quiet() && listener.resultPath() == first);
        // Someone who insists on one language gets that for the whole video, next to the other result.
        qunsetenv("PLAYER_TEST_EXIT");
        qunsetenv("PLAYER_TEST_PARTS");
        create("ja", true);
        CHECK(listener.busy() && until(quiet) && listener.error().isEmpty() && listener.resultTitle() == "Japanese · Transcribed");
        CHECK(mixed.generatedSubtitles().size() == 2 && saved().size() == 2);
        qputenv("PLAYER_TEST_EXIT", "1");
        create("ja", true);
        CHECK(quiet() && listener.resultTitle() == "Japanese · Transcribed");
        create("auto", false);
        CHECK(quiet() && listener.resultTitle() == "Japanese and Spanish · Transcribed");

        // Before Player looked for other languages, it only remembered which one it heard.
        mixed = {};
        qunsetenv("PLAYER_TEST_EXIT");
        create("ja", true);
        CHECK(until(quiet) && mixed.generatedSubtitles().size() == 1);
        auto old = mixed.generatedSubtitles().first();
        old.detection = QString(64, 'a');
        mixed.rememberGenerated(old);
        qputenv("PLAYER_TEST_LANGUAGE", "auto");
        create("auto", false);
        CHECK(listener.busy() && until(quiet) && listener.error().isEmpty() && mixed.generatedSubtitles().size() == 1);
        CHECK(mixed.generatedSubtitles().first().detection != old.detection && mixed.generatedSubtitles().first().parts.isEmpty());
        qputenv("PLAYER_TEST_EXIT", "1");
        create("auto", false);
        CHECK(quiet() && listener.error().isEmpty() && listener.resultTitle() == "Japanese · Transcribed");
        jobs.removeLast();
    }
    QFile changed(video);
    CHECK(changed.open(QFile::Append) && changed.write("edit") == 4);
    changed.close();
    task.start("base", false, "ja");
    CHECK(task.busy());
    task.cancel();

    // Files have to be there before a job starts.
    task.start("base", true, "ja");
    CHECK(idle() && !models.busy() && !task.error().isEmpty() && successes == 7);
    models.download({"silero"});
    CHECK(until([&] { return !models.busy(); }) && !models.resolve("silero").path.isEmpty());
    qunsetenv("PLAYER_TEST_EXIT");
    qputenv("PLAYER_TEST_LANGUAGE", "ja");
    task.start("base", true, "ja", false);
    CHECK(until(idle) && successes == 8 && !selected && task.resultTitle() == "Japanese · Transcribed with extra pass");
    task.show();
    CHECK(selected && task.resultLanguage() == "ja");

    // When each sound in a file was heard, in tenths of a second.
    qputenv("PLAYER_TEST_SOUNDS", "1");
    const auto sounds = [&](const QString &file, double seconds, int stream = 0, double start = 0) {
        QList<int> result;
        task.setSource(file, true, seconds, {QVariantMap{{"trackId", 1}, {"stream", stream}, {"selected", true}}}, start);
        task.start("base", false, "en");
        if (!until(idle) || !task.error().isEmpty()) {
            qCritical() << QFileInfo(file).fileName() << task.error();
            return result;
        }
        QFile srt(task.resultPath());
        if (!srt.open(QFile::ReadOnly)) return result;
        for (const auto &line : QString::fromUtf8(srt.readAll()).split('\n'))
            if (line.contains(" --> ")) result.append(qRound(QTime::fromString(line.left(12), "HH:mm:ss,zzz").msecsSinceStartOfDay() / 100.));
        return result;
    };
    const auto ffmpeg = [](const QStringList &args) {
        // FFmpeg 9.1's AAC encoder can hang on sound that starts after silence.
        QProcess process;
        process.setProcessChannelMode(QProcess::ForwardedChannels);
        process.start("ffmpeg", QStringList{"-nostdin", "-v", "error", "-y"} + args);
        return process.waitForFinished(60000) && process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
    };
    // Half-second tones at 1, 4 and 7 s, with one damaged packet at 2.1 s.
    const auto intact = dir.filePath("intact.mkv"), damaged = dir.filePath("damaged.mkv");
    CHECK(ffmpeg({"-f", "lavfi", "-i", "aevalsrc=0.5*sin(2*PI*440*t)*between(mod(t\\,3)\\,1\\,1.5):s=48000:d=9", "-c:a", "aac", intact}));
    CHECK(ffmpeg({"-i", intact, "-c", "copy", "-bsf:a", "noise=amount=if(eq(n\\,100)\\,1\\,0)", damaged}));
    CHECK(sounds(intact, 9) == (QList<int>{10, 40, 70}));
    CHECK(sounds(damaged, 9) == (QList<int>{10, 40, 70}));
    // Mono silences a track that is inverted in one channel, or leaves only a trace of it.
    for (const auto *codec : {"flac", "ac3"}) {
        const auto inverted = dir.filePath(QString("inverted-%1.mkv").arg(codec));
        CHECK(ffmpeg({"-i", intact, "-af", "pan=stereo|c0=c0|c1=-1*c0", "-c:a", codec, inverted}));
        CHECK(sounds(inverted, 9) == (QList<int>{10, 40, 70}));
    }
    // The same tones, switching from stereo to 5.1 at 3 s.
    const auto switched = dir.filePath("switched.mkv"), stereo = dir.filePath("stereo.mkv"), surround = dir.filePath("surround.mkv");
    CHECK(ffmpeg({"-t", "3", "-i", intact, "-ac", "2", "-c:a", "ac3", stereo}));
    CHECK(ffmpeg({"-ss", "3", "-i", intact, "-af", "pan=5.1|FC=c0", "-c:a", "ac3", surround}));
    QFile list(dir.filePath("parts.txt"));
    CHECK(list.open(QFile::WriteOnly) && list.write("file stereo.mkv\nfile surround.mkv\n") > 0);
    list.close();
    CHECK(ffmpeg({"-f", "concat", "-i", list.fileName(), "-c", "copy", switched}));
    CHECK(sounds(switched, 9) == (QList<int>{10, 40, 70}));
    // In a TS file whose sound starts 2 s after the picture, playback counts from the picture.
    const auto late = dir.filePath("late.ts");
    CHECK(ffmpeg({"-f", "lavfi", "-i", "color=black:s=64x64:r=25:d=11", "-itsoffset", "2", "-i", intact,
                  "-c:v", "mpeg2video", "-c:a", "mp2", "-muxdelay", "0", "-muxpreload", "0", "-output_ts_offset", "10", late}));
    CHECK(sounds(late, 11, 1, 10) == (QList<int>{30, 60, 90}));
#ifdef PLAYER_GGML_VULKAN
    // A GPU job that stops answering is given up and runs on the processor. One the helper had to
    // move to the processor keeps the next jobs off the GPU.
    const auto attempt = [&](const QByteArray &mode, bool &retried, const QString &action = "transcribe") {
        qputenv("PLAYER_TEST_GPU_MODE", mode);
        WhisperProcess process(nullptr);
        QString result = "none";
        QObject::connect(&process, &WhisperProcess::complete, [&](const QString &error) {
            result = error;
            retried = process.retryOnCpu(error);
        });
        process.run(helper, QJsonObject{{"action", action}, {"model", video}});
        if (!waitUntil([&] { return result != "none"; }, {})) return QString("no end");
        return result;
    };
    WhisperProcess::patience() = {500, 500};
    bool retried = false;
    WhisperProcess::gpuFailed() = false;
    CHECK(attempt("stall", retried, "probe").isEmpty() && !retried && !WhisperProcess::gpuFailed());
    CHECK(attempt("stall", retried) == "process" && retried && WhisperProcess::gpuFailed());
    CHECK(attempt("stall", retried).isEmpty() && !retried);
    WhisperProcess::gpuFailed() = false;
    CHECK(attempt("fallback", retried).isEmpty() && !retried && WhisperProcess::gpuFailed());
    qunsetenv("PLAYER_TEST_GPU_MODE");
#endif
    return 0;
}
