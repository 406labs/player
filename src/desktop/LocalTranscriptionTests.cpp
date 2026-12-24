#include "LocalTranscription.h"
#include "TranscriptionLanguage.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSettings>
#include <QTemporaryDir>
#include <QThread>
#include <QtEndian>

#define CHECK(test) do { if (!(test)) { qCritical("Failure at %d: %s", __LINE__, #test); return 1; } } while (0)

namespace {
const QByteArray digest(64, 'b');
int simulateHelper() {
    QFile input;
    CHECK(input.open(stdin, QFile::ReadOnly));
    const auto request = QJsonDocument::fromJson(input.readAll()).object();
    std::printf("{\"event\":\"ready\",\"backend\":\"cpu\",\"family\":\"base\"}\n");
    if (request["action"] == "probe") {
        std::printf("{\"event\":\"done\",\"digest\":\"%s\"}\n", digest.constData());
        return 0;
    }
    QFile pcm("audio.pcm");
    CHECK(pcm.open(QFile::ReadOnly));
    CHECK(pcm.size() >= 31990);
    const auto data = pcm.read(32000);
    // A half second of silence then the selected channel. The first stream
    // would have a different value and no leading silence.
    CHECK(qAbs(qFromLittleEndian<qint16>(data.constData() + 8000)) <= 1);
    CHECK(qAbs(qFromLittleEndian<qint16>(data.constData() + 24000) - 8192) < 10);
    CHECK(request["digest"] == QString::fromLatin1(digest));
    CHECK(request["language"] == qEnvironmentVariable("PLAYER_TEST_LANGUAGE"));
    std::printf("{\"event\":\"progress\",\"pass\":1,\"percent\":12}\n");
    std::fflush(stdout);
    if (qEnvironmentVariableIsSet("PLAYER_TEST_WAIT")) {
        QFile marker(qEnvironmentVariable("PLAYER_TEST_WAIT"));
        CHECK(marker.open(QFile::WriteOnly));
        marker.write(QDir::currentPath().toUtf8());
        marker.close();
        QThread::sleep(15);
        return 1;
    }
    if (qEnvironmentVariableIsSet("PLAYER_TEST_EXIT")) return 1;
    QFile srt("result.srt");
    CHECK(srt.open(QFile::WriteOnly));
    srt.write("1\n00:00:00,500 --> 00:00:01,000\nTest.\n\n");
    srt.close();
    std::printf("{\"event\":\"done\",\"language\":\"ja\"}\n");
    return 0;
}
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    if (qEnvironmentVariableIsSet("PLAYER_TEST_WHISPER")) return simulateHelper();
    using namespace TranscriptionLanguage;
    CHECK(tag("jpn") == "ja" && tag("en-US") == "en" && tag("chi") == "zh" && tag("spa") == "es");
    CHECK(tag("und").isEmpty() && tag("en/ja").isEmpty());
    CHECK(decide({{"ja", .91f}, {"ja", .84f}, {"ja", .95f}}).certain);
    CHECK(!decide({{"ja", .91f}, {"en", .81f}}).certain);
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
    TranscriptionModels models(network, dir.filePath("models"), helper);
    const auto weights = dir.filePath("fake.bin");
    QFile model(weights);
    CHECK(model.open(QFile::WriteOnly) && model.write("test") == 4);
    model.close();
    models.link("base", QUrl::fromLocalFile(weights));
    auto until = [&](auto condition) {
        QElapsedTimer clock;
        clock.start();
        while (!condition() && clock.elapsed() < 5000) app.processEvents(QEventLoop::AllEvents, 10);
        return condition();
    };
    CHECK(until([&] { return !models.busy(); }));
    CHECK(models.resolve("base").path == weights);
    PlaybackRecord record;
    bool selected = false;
    auto attach = [&](const GeneratedSubtitle &result, bool select) {
        record.rememberGenerated(result);
        selected = select;
        return true;
    };
    LocalTranscription task(models, record, attach, helper, dir.filePath("cache"));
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
    qputenv("PLAYER_TEST_LANGUAGE", "ja");
    task.start("base", false, "auto");
    task.cancel(); // During extraction or child start.
    CHECK(idle() && !successes);
    task.setSource(video, true, 200000, {japanese});
    task.start("base", false, "auto");
    CHECK(idle() && !task.error().isEmpty() && !successes);
    task.setSource(video, true, 2, {japanese});
    const auto marker = dir.filePath("running");
    qputenv("PLAYER_TEST_WAIT", marker.toUtf8());
    for (int i = 0; i < 3; ++i) {
        task.setSource(video, true, 2, {japanese});
        task.start("base", false, "auto");
        CHECK(until([&] { return QFileInfo(marker).size() > 0; }) && task.busy());
        QFile proof(marker);
        CHECK(proof.open(QFile::ReadOnly));
        const auto staged = QString::fromUtf8(proof.readAll());
        CHECK(QFileInfo(staged).isDir());
        CHECK(proof.remove());
        if (i == 0) task.cancel();
        if (i == 1) task.setSource(video, true, 2, {english});
        if (i == 2) task.clear();
        CHECK(idle() && !QFileInfo::exists(staged) && successes == 0);
    }
    qunsetenv("PLAYER_TEST_WAIT");
    qputenv("PLAYER_TEST_EXIT", "1");
    task.setSource(video, true, 2, {japanese});
    task.start("base", false, "auto");
    CHECK(until(idle) && !task.error().isEmpty() && !successes);
    qunsetenv("PLAYER_TEST_EXIT");
    japanese["lang"] = "eng";
    task.setSource(video, true, 2, {japanese});
    task.start("base", false, "ja");
    CHECK(until(idle) && task.error().isEmpty() && successes == 1 && selected);
    const auto cached = task.resultPath();
    CHECK(QFile::exists(cached) && !task.saved());
    qputenv("PLAYER_TEST_EXIT", "1");
    task.start("base", false, "ja");
    CHECK(idle() && task.resultPath() == cached && successes == 2);
    const auto collision = dir.filePath("video with spaces.Whisper Standard.ja.srt");
    QFile original(collision);
    CHECK(original.open(QFile::WriteOnly) && original.write("other") == 5);
    original.close();
    task.saveTo(QUrl::fromLocalFile(dir.filePath("not a directory")));
    CHECK(!task.error().isEmpty() && task.resultPath() == cached && QFile::exists(cached));
    task.saveBeside();
    CHECK(task.error().isEmpty() && task.saved() && task.resultPath() != collision && !selected);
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
    task.start("base", false, "ja");
    CHECK(task.busy() && until(idle) && successes == 5);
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
    QFile changed(video);
    CHECK(changed.open(QFile::Append) && changed.write("edit") == 4);
    changed.close();
    task.start("base", false, "ja");
    CHECK(task.busy());
    task.cancel();
    return 0;
}
