#include "LocalTranslation.h"
#include "WhisperProtocol.h"
#include "translation/TranslationModel.h"
#include <QElapsedTimer>
#include <QJsonArray>
#include <QProcess>
#include <QSettings>
#include <QTemporaryDir>
#include <QThread>
#include <cstdio>

#define CHECK(test) do { if (!(test)) { qCritical("Failure at %d: %s", __LINE__, #test); return 1; } } while (0)

namespace {
bool writeFile(const QString &path, const QByteArray &data) {
    QFile file(path);
    return file.open(QFile::WriteOnly | QFile::NewOnly) && file.write(data) == data.size() && file.flush();
}

QByteArray readFile(const QString &path) {
    QFile file(path);
    return file.open(QFile::ReadOnly) ? file.readAll() : QByteArray{};
}

bool until(const std::function<bool()> &condition) {
    QElapsedTimer timer;
    timer.start();
    while (!condition()) {
        if (timer.elapsed() > 12000) return false;
        QCoreApplication::processEvents();
        QThread::msleep(5);
    }
    return true;
}

// The GUI smoke test also uses this executable. No inference or remote
// requests are necessary for a clean checkout to exercise the process boundary.
int simulate() {
    QFile input;
    CHECK(input.open(stdin, QFile::ReadOnly));
    const auto job = QJsonDocument::fromJson(input.readAll()).object();
    const auto model = readFile(job["model"].toString());
    const bool smoke = qEnvironmentVariable("PLAYER_QT_TRANSLATION_TEST") == "fixture";
    const auto digest = smoke && model == "fixture" ? QByteArray(TranslationModel::digest)
        : QCryptographicHash::hash(model, QCryptographicHash::Sha256).toHex();
    std::puts(R"({"event":"ready","backend":"cpu","family":"index"})");
    const auto mode = qgetenv("PLAYER_TEST_TRANSLATE");
    if (job["action"] == "translate") {
        CHECK(!job.contains("audio") && !job.contains("media") && job["to"] == "Spanish");
        const auto path = job["source"].toString();
        const auto source = QJsonDocument::fromJson(readFile(path)).array();
        CHECK(!source.isEmpty());
        std::puts(R"({"event":"progress","pass":1,"percent":50})");
        std::fflush(stdout);
        if (mode == "wait") {
            CHECK(writeFile(qEnvironmentVariable("PLAYER_TEST_TRANSLATE_MARKER"), QFileInfo(path).absolutePath().toUtf8()));
            QThread::sleep(20);
        }
        if (smoke) QThread::msleep(750);
        QJsonArray rows;
        for (const auto &cue : source) {
            QJsonArray translated;
            for (const auto &part : cue.toArray()) translated.append("ES " + part.toString());
            rows.append(translated);
        }
        if (mode == "malformed") rows.removeLast();
        CHECK(writeFile(job["destination"].toString(), QJsonDocument(rows).toJson()));
    }
    std::printf("{\"event\":\"done\",\"warning\":%s,\"digest\":\"%s\"}\n",
                mode == "warn" ? "true" : "false", digest.constData());
    return 0;
}
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    if (qEnvironmentVariableIsSet("PLAYER_TEST_TRANSLATE") || qEnvironmentVariable("PLAYER_QT_TRANSLATION_TEST") == "fixture")
        return simulate();
    QTemporaryDir temp;
    CHECK(temp.isValid());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temp.path());
    QCoreApplication::setOrganizationName("test");

    const auto modelFile = temp.filePath(TranslationModel::file);
    const auto wrong = temp.filePath("wrong.gguf");
    CHECK(writeFile(modelFile, "fixture") && writeFile(wrong, "different"));
    // The real helper should reject an unrelated file, even with a valid extension.
    QProcess probe;
    probe.start(app.arguments().value(1), QStringList{});
    CHECK(probe.waitForStarted());
    probe.write(QJsonDocument(QJsonObject{{"action","probe"}, {"model", wrong}}).toJson());
    probe.closeWriteChannel();
    CHECK(probe.waitForFinished() && probe.exitCode() != 0);
    WhisperProtocol::Reader events;
    CHECK(events.feed(probe.readAllStandardOutput()) && events.finished() && events.error == "changed");

    const auto file = temp.filePath("Episode.en.srt");
    const auto video = temp.filePath("Episode.mkv");
    const QByteArray text("1\n00:00:00,125 --> 00:00:01,250\n- Come in.\n- No.\n\n"
                          "2\n00:00:01,500 --> 00:00:02,500\nSee you.\n\n");
    CHECK(writeFile(file, text));
    // No audio stream. Exercise an embedded text track and an external SRT.
    CHECK(QProcess::execute("ffmpeg", {"-nostdin", "-v", "error", "-f", "lavfi", "-i", "color=black:s=64x64:r=2:d=4",
        "-i", file, "-map", "0:v", "-map", "1:s", "-c:v", "ffv1", "-c:s", "ass", video}) == 0);
    QNetworkAccessManager network;
    auto catalog = TranscriptionModels::translationCatalog();
    CHECK(catalog.size() == 1 && catalog[0].url.fileName() == TranslationModel::file &&
          catalog[0].sha == TranslationModel::digest && catalog[0].bytes == TranslationModel::bytes);
    catalog[0].bytes = 7;
    catalog[0].sha = QCryptographicHash::hash("fixture", QCryptographicHash::Sha256).toHex();
    const auto helper = app.applicationFilePath();
    qputenv("PLAYER_TEST_TRANSLATE", "normal");
    TranscriptionModels models(network, temp.path(), helper, catalog);
    PlaybackRecord record;
    GeneratedSubtitle attached;
    bool selected = false;
    int count = 0;
    const auto attach = [&](const GeneratedSubtitle &track, bool select) {
        attached = track;
        selected = select;
        ++count;
        record.rememberGenerated(track);
        return true;
    };
    const auto cache = temp.filePath("cache");
    LocalTranslation task(models, record, attach, helper, cache);
    const auto idle = [&] { return !task.busy() && !models.busy(); };
    QVariantMap external{{"selected", true}, {"codec", "subrip"}, {"key", "source"}, {"external", file},
                         {"lang", "eng"}, {"label", "English"}};
    QVariantMap embedded{{"selected", true}, {"codec", "ass"}, {"key", "embedded"}, {"stream", 1}, {"lang", "und"}};
    task.setSource(video, {});
    CHECK(!task.available());
    auto bitmap = embedded;
    bitmap["codec"] = "hdmv_pgs_subtitle";
    task.setSource(video, {bitmap});
    CHECK(!task.available());
    task.setSource(video, {external});
    CHECK(task.available() && task.sourceLanguage() == "en" && task.track() == "English");
    QSettings settings;
    settings.setValue("translation/target", "fr");
    settings.setValue("openSubtitles/language", "es");
    CHECK(task.preferredTarget() == "es");
    settings.setValue("playbackSettings/subtitleLanguage", "pt-br");
    CHECK(task.preferredTarget() == "pt");
    settings.setValue("playbackSettings/subtitleLanguage", "zh-tw");
    CHECK(task.preferredTarget() == "zh");
    settings.setValue("playbackSettings/subtitleLanguage", "en");
    CHECK(task.preferredTarget() == "fr");
    settings.setValue("playbackSettings/subtitleLanguage", "auto");
    settings.setValue("trackChoices/subtitles", QVariantMap{{"language", "ja"}});
    CHECK(task.preferredTarget() == "ja");
    settings.remove("trackChoices/subtitles");
    CHECK(task.preferredTarget() == "fr");
    task.start("en", "es");
    CHECK(idle() && !task.error().isEmpty());
    CHECK(models.items().first().toMap()["candidate"].toUrl().toLocalFile() == modelFile);
    models.link("index", QUrl::fromLocalFile(wrong));
    CHECK(until(idle) && !models.error().isEmpty() && models.resolve("index").path.isEmpty());
    models.link("index", QUrl::fromLocalFile(modelFile));
    CHECK(until(idle) && models.resolve("index").path == modelFile);
    task.start("en", "en");
    CHECK(idle() && !task.error().isEmpty());

    const auto marker = temp.filePath("running");
    qputenv("PLAYER_TEST_TRANSLATE_MARKER", marker.toUtf8());
    qputenv("PLAYER_TEST_TRANSLATE", "wait");
    task.start("en", "es");
    CHECK(until([&] { return task.progress() == .5 && !readFile(marker).isEmpty(); }));
    settings.setValue("playbackSettings/subtitleLanguage", "de");
    CHECK(task.preferredTarget() == "es");
    const auto jobFolder = QString::fromUtf8(readFile(marker));
    CHECK(QFileInfo(jobFolder).isDir());
    models.remove("index");
    CHECK(models.resolve("index").path == modelFile);
    task.cancel();
    CHECK(idle() && !QFileInfo::exists(jobFolder) && !count && readFile(file) == text);
    CHECK(task.preferredTarget() == "de");
    settings.setValue("playbackSettings/subtitleLanguage", "auto");
    qputenv("PLAYER_TEST_TRANSLATE", "malformed");
    task.start("en", "es");
    CHECK(until(idle) && !task.error().isEmpty() && !count && !QFileInfo::exists(cache));
    qputenv("PLAYER_TEST_TRANSLATE", "normal");
    task.start("en", "es");
    CHECK(task.busy());
    SubtitleTiming timing;
    timing.rate = 1.2;
    timing.offset = .2;
    timing.shiftFollowing(1.5, .15);
    record.setSubtitleTiming("source", timing);
    task.setSource(video, {embedded});
    CHECK(until(idle) && count == 1 && !selected && task.error().isEmpty());
    const auto initial = attached;
    const auto translated = initial.read(initial.path);
    CHECK(translated.contains("00:00:00,350 --> 00:00:01,700\n– ES Come in.\n– ES No."));
    CHECK(translated.contains("00:00:02,150 --> 00:00:03,350\nES See you."));
    CHECK(initial.language == "es" && initial.title() == "Translated" && initial.translatedFrom == "en");
    const auto existing = temp.filePath("Episode.Translated.es.srt");
    CHECK(writeFile(existing, "keep me"));
    task.saveBeside();
    CHECK(count == 2 && task.saved() && !selected && readFile(existing) == "keep me" && readFile(file) == text);
    CHECK(task.resultPath().endsWith("Episode.Translated (2).es.srt") && readFile(task.resultPath()) == translated);
    CHECK(record.generatedSubtitles().value(initial.id).title() == initial.title());
    CHECK(record.generatedSubtitles().value(initial.id).path == task.resultPath());

    CHECK(task.sourceLanguage() == "auto" && task.preferredTarget() == "es");
    qputenv("PLAYER_TEST_TRANSLATE", "warn");
    task.start("auto", "es");
    CHECK(until(idle) && count == 3 && selected && !task.status().isEmpty() && attached.warning);
    CHECK(attached.read(attached.path).contains("ES See you.") && attached.id != initial.id);
    CHECK(record.generatedSubtitles().size() == 2 && initial.read(initial.path) == translated);

    auto whisper = external;
    whisper["generated"] = true;
    whisper["label"] = "Whisper Standard";
    task.setSource(video, {whisper});
    task.start("en", "es");
    task.subtitleChosen();
    CHECK(until(idle) && count == 4 && !selected && attached.title() == "Translated");
    task.start("en", "es");
    task.clear();
    CHECK(idle() && task.resultPath().isEmpty() && count == 4);
    task.setSource(video, {external});
    task.start("en", "es");
    QFile changed(file);
    CHECK(changed.open(QFile::Append) && changed.write("\n") == 1);
    changed.close();
    CHECK(until(idle) && count == 4 && !task.error().isEmpty());
    models.remove("index");
    CHECK(models.resolve("index").path.isEmpty() && readFile(modelFile) == "fixture");
    return 0;
}
