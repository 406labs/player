#include "LocalTranslation.h"
#include "CpuFeatures.h"
#include "CrashedJob.h"
#include "SimulatedDetector.h"
#include "TestWait.h"
#include "WhisperProtocol.h"
#include <QJsonArray>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QTemporaryDir>
#include <QThread>
#include <cstdio>
#include <cstdlib>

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

// The GUI smoke test also uses this executable. No inference or remote
// requests are necessary for a clean checkout to exercise the process boundary.
int simulate() {
    QFile input;
    CHECK(input.open(stdin, QFile::ReadOnly));
    const auto job = QJsonDocument::fromJson(input.readAll()).object();
    const auto model = readFile(job["model"].toString());
    const bool smoke = qEnvironmentVariable("PLAYER_QT_TRANSLATION_TEST") == "fixture";
    const auto digest = smoke && model == "fixture" ? job["digest"].toString().toLatin1()
        : QCryptographicHash::hash(model, QCryptographicHash::Sha256).toHex();
    const auto mode = qgetenv("PLAYER_TEST_TRANSLATE");
    // Fails on the GPU and works on the processor. The file lists where each try ran.
    if (mode == "gpu") {
        QFile tries(qEnvironmentVariable("PLAYER_TEST_TRANSLATE_TRIES"));
        CHECK(tries.open(QFile::Append) && tries.write(job["cpu"].toBool() ? "cpu " : "gpu ") == 4);
        tries.close();
        if (!job["cpu"].toBool()) {
            std::printf("{\"event\":\"ready\",\"backend\":\"%s\",\"family\":\"index\"}\n", WhisperProtocol::gpu);
            std::fflush(stdout);
            std::_Exit(1);
        }
    }
    std::puts(R"({"event":"ready","backend":"cpu","family":"index"})");
    if (job["action"] == "translate") {
        CHECK(!job.contains("audio") && !job.contains("media") && !job["tuning"].toObject().isEmpty() && job["to"] == "Spanish");
        const auto path = job["source"].toString();
        const auto source = QJsonDocument::fromJson(readFile(path)).array();
        CHECK(!source.isEmpty());
        // What the helper was asked to do.
        if (const auto asked = qEnvironmentVariable("PLAYER_TEST_TRANSLATE_ASKED"); !asked.isEmpty()) {
            QFile::remove(asked);
            CHECK(writeFile(asked, job["from"].toString().toUtf8() + ' ' + QByteArray::number(source.size())));
        }
        std::puts(R"({"event":"progress","pass":1,"percent":50})");
        std::fflush(stdout);
        if (mode == "wait") {
            CHECK(writeFile(qEnvironmentVariable("PLAYER_TEST_TRANSLATE_MARKER"), QFileInfo(path).absolutePath().toUtf8()));
            QThread::sleep(beyondPatience);
        }
        // Works until the test removes this file, and is as far along as the test writes into it.
        if (const auto marker = qEnvironmentVariable("PLAYER_TEST_TRANSLATE_MARKER"); mode == "hold") {
            CHECK(writeFile(marker, "50"));
            int percent = 50;
            for (int i = 0; i < patience * 100 && QFile::exists(marker); ++i) {
                QThread::msleep(10);
                const int written = readFile(marker).toInt();
                if (!written || written == percent) continue;
                std::printf("{\"event\":\"progress\",\"pass\":1,\"percent\":%d}\n", percent = written);
                std::fflush(stdout);
            }
        } else if (smoke) QThread::msleep(750);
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
    // Answers come at once here. DriveChecks.inc has the late ones.
    DriveQuestion::patience = 10000;
    QTemporaryDir temp;
    CHECK(temp.isValid());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temp.path());
    QCoreApplication::setOrganizationName("test");

    const auto modelFile = temp.filePath(ModelCatalog::translation().models.first().url.fileName());
    const auto wrong = temp.filePath("wrong.gguf");
    CHECK(writeFile(modelFile, "fixture") && writeFile(wrong, "different"));
    // The real helper names the CPU features it runs with. The build itself has no AVX2, so where
    // every Haswell instruction runs, seeing AVX2 means a faster variant loaded.
    QProcess version;
    version.start(app.arguments().value(1), QStringList{"--version"});
    CHECK(version.waitForFinished() && version.exitCode() == 0);
    static const QRegularExpression named(R"(^Player Translate .+ \(CPU: ([A-Z0-9_ ]+)(; GPU: .+)?\)$)");
    const auto features = named.match(QString::fromUtf8(version.readAllStandardOutput()).trimmed());
    CHECK(features.hasMatch());
#ifndef Q_OS_MACOS
    // Without OpenMP, a job almost stops while another program is busy.
    CHECK(features.captured(1).split(' ').contains("OPENMP"));
#endif
#ifdef PLAYER_GGML_VARIANTS
    if ((CpuFeatures::detect() & CpuFeatures::Haswell) == CpuFeatures::Haswell)
        CHECK(features.captured(1).split(' ').contains("AVX2"));
#endif
    // The real helper should reject an unrelated file, even with a valid extension.
    QProcess probe;
    probe.start(app.arguments().value(1), QStringList{});
    CHECK(probe.waitForStarted());
    probe.write(QJsonDocument(QJsonObject{{"action","probe"}, {"model", wrong}, {"family", "index"},
        {"bytes", 9}, {"digest", QString(64, '0')}}).toJson());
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
    auto catalog = ModelCatalog::translation();
    catalog.models[0].bytes = 7;
    catalog.models[0].sha = QCryptographicHash::hash("fixture", QCryptographicHash::Sha256).toHex();
    const auto helper = app.applicationFilePath();
    qputenv("PLAYER_TEST_TRANSLATE", "normal");
    TranscriptionModels models(network, temp.path(), helper, catalog);
    PlaybackRecord record;
    GeneratedSubtitle attached;
    bool selected = false;
    int count = 0;
    const auto attach = [&](const GeneratedSubtitle &track, bool select, const auto &done) {
        attached = track;
        selected = select;
        ++count;
        record.rememberGenerated(track);
        done(true);
    };
    const auto cache = temp.filePath("cache");
    LocalTranslation task(models, record, attach, helper, cache);
    QList<const QObject *> jobs{&task, &models};
    const auto until = [&](auto condition) { return waitUntil(condition, jobs); };
    const auto idle = [&] { return !task.busy() && !models.busy(); };
    QVariantMap external{{"selected", true}, {"codec", "subrip"}, {"key", "source"}, {"external", file},
                         {"lang", "eng"}, {"label", "English"}};
    QVariantMap embedded{{"selected", true}, {"codec", "ass"}, {"key", "embedded"}, {"stream", 1}, {"lang", "und"}};
    CHECK(!LocalTranslation::issue(video, {}).isEmpty());
    auto bitmap = embedded;
    bitmap["codec"] = "hdmv_pgs_subtitle";
    CHECK(!LocalTranslation::issue(video, bitmap).isEmpty());
    CHECK(LocalTranslation::issue(video, external).isEmpty() && LocalTranslation::issue(video, embedded).isEmpty());
    task.setSource(video, {external});
    task.start(external, "en", "es");
    CHECK(idle() && !task.error().isEmpty());
    CHECK(models.items().first().toMap()["candidate"].toUrl().toLocalFile() == modelFile);
    models.link("index", QUrl::fromLocalFile(wrong));
    CHECK(until(idle) && !models.error().isEmpty() && models.resolve("index").path.isEmpty());
    models.link("index", QUrl::fromLocalFile(modelFile));
    CHECK(until(idle) && models.resolve("index").path == modelFile);
    task.start(external, "en", "en");
    CHECK(idle() && !task.error().isEmpty());
    if (willCrash()) {
        task.start(external, "en", "es");
        CHECK(crashDuringJob());
    }
    CHECK(removedAfterCrash(temp.filePath("crash"), "player-translate-"));

    const auto marker = temp.filePath("running");
    qputenv("PLAYER_TEST_TRANSLATE_MARKER", marker.toUtf8());
    qputenv("PLAYER_TEST_TRANSLATE", "wait");
    task.start(external, "en", "es");
    CHECK(until([&] { return task.progress() == .5 && !readFile(marker).isEmpty(); }));
    const auto jobFolder = QString::fromUtf8(readFile(marker));
    CHECK(QFileInfo(jobFolder).isDir());
    models.remove("index");
    CHECK(models.resolve("index").path == modelFile);
    task.cancel();
    CHECK(idle() && !count && readFile(file) == text);
    CHECK(until([&] { return !QFileInfo::exists(jobFolder); }));
    qputenv("PLAYER_TEST_TRANSLATE", "malformed");
    task.start(external, "en", "es");
    CHECK(until(idle) && !task.error().isEmpty() && !count && !QFileInfo::exists(cache));
    qputenv("PLAYER_TEST_TRANSLATE", "normal");
    task.start(external, "en", "es");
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
    CHECK(initial.language == "es" && initial.title() == "Spanish · Translated from English" && initial.translatedFrom == "en");
    const auto existing = temp.filePath("Episode.Translated.es.srt");
    CHECK(writeFile(existing, "keep me"));
    task.saveBeside();
    CHECK(count == 2 && task.saved() && !selected && readFile(existing) == "keep me" && readFile(file) == text);
    CHECK(task.resultPath().endsWith("Episode.Translated (2).es.srt") && readFile(task.resultPath()) == translated);
    CHECK(record.generatedSubtitles().value(initial.id).title() == initial.title());
    CHECK(record.generatedSubtitles().value(initial.id).path == task.resultPath());

    qputenv("PLAYER_TEST_TRANSLATE", "warn");
    task.start(embedded, "auto", "es");
    CHECK(until(idle) && count == 3 && selected && !task.status().isEmpty() && attached.warning);
    CHECK(attached.read(attached.path).contains("ES See you.") && attached.id != initial.id);
    CHECK(record.generatedSubtitles().size() == 2 && initial.read(initial.path) == translated);

    auto whisper = external;
    whisper["generated"] = true;
    whisper["label"] = "English · Transcribed";
    task.setSource(video, {whisper});
    task.start(whisper, "en", "es");
    task.subtitleChosen();
    CHECK(until(idle) && count == 4 && !selected && attached.title() == "Spanish · Translated from English");
    task.start(whisper, "en", "es");
    task.clear();
    CHECK(idle() && task.resultPath().isEmpty() && count == 4);
    task.setSource(video, {external});
    task.start(external, "en", "es");
    QFile changed(file);
    CHECK(changed.open(QFile::Append) && changed.write("\n") == 1);
    changed.close();
    CHECK(until(idle) && count == 4 && !task.error().isEmpty());

    // With the language detector, the text says which language it's in.
    qputenv("PLAYER_TEST_TRANSLATE", "normal");
    const auto asked = temp.filePath("asked");
    qputenv("PLAYER_TEST_TRANSLATE_ASKED", asked.toUtf8());
    bool installed = true;
    LocalTranslation knowing(models, record, attach, helper, cache, [&] { return installed ? testDetector() : nullptr; });
    jobs << &knowing;
    int made = 0;
    // Translates subtitles into Spanish and says which language Player took them for, and how many lines it translated.
    const auto run = [&](const QStringList &languages, const QString &label, const QString &from, bool certain = false) {
        const auto path = temp.filePath(QString("Written %1.srt").arg(++made));
        if (!writeFile(path, testSubtitles(languages))) return QByteArray("no file");
        QFile::remove(asked);
        const QVariantMap track{{"selected", true}, {"codec", "subrip"}, {"key", path}, {"external", path}, {"lang", label}};
        knowing.setSource(video, {track});
        count = 0;
        knowing.start(track, from, "es", true, certain);
        if (!until([&] { return !knowing.busy(); })) return QByteArray("no end");
        return readFile(asked);
    };
    const QStringList japanese(8, "ja"), english(8, "en"), spanish(8, "es"), serbian(8, "sr");
    CHECK(run(japanese, {}, "auto") == "Japanese 8" && attached.title() == "Spanish · Translated from Japanese" && knowing.detected() == "ja");
    CHECK(run(english, "eng", "en") == "English 8" && knowing.error().isEmpty());
    // The label and the text disagree. Either can be wrong, so someone has to say.
    CHECK(run(japanese, "eng", "en").isEmpty() && !count && knowing.needsLanguage());
    CHECK(knowing.error().contains("labeled English") && knowing.error().contains("like Japanese"));
    CHECK(run(spanish, "eng", "en").isEmpty() && !count && knowing.needsLanguage());
    CHECK(run(japanese, "eng", "en", true) == "English 8" && run(japanese, "eng", "ja", true) == "Japanese 8" && !knowing.needsLanguage());
    // The detector can't know better about a language it has never seen.
    CHECK(run(japanese, "ger", "de") == "German 8" && !knowing.needsLanguage());
    // Someone who chose the language knows better.
    CHECK(run(japanese, {}, "en", true) == "English 8" && attached.translatedFrom == "en" && knowing.detected().isEmpty());
    CHECK(run(spanish, {}, "en", true) == "English 8");
    // Nothing to translate.
    CHECK(run(spanish, {}, "auto").isEmpty() && !count && knowing.error().contains("already in Spanish") && !knowing.needsLanguage());
    // Too little to tell. A label is better than nothing, and without one Player asks.
    CHECK(run({"ja", "ja"}, "eng", "en") == "English 2" && attached.translatedFrom == "en");
    CHECK(run({"ja", "ja"}, {}, "auto").isEmpty() && !count && knowing.needsLanguage() && !knowing.error().isEmpty());
    // A language that the model has no name for.
    CHECK(run(serbian, {}, "auto") == " 8" && !knowing.needsLanguage());
    CHECK(run({"sr", "sr"}, "srp", "auto") == " 2");
    // Lines that are in Spanish already stay as they are, in their places.
    CHECK(run(english + QStringList(4, "es") + english, "eng", "en") == "English 16");
    const auto mixed = attached.read(attached.path);
    CHECK(mixed.contains("\nES en 8 and") && mixed.contains("\nes 9 and") && mixed.contains("\nes 12 and") && mixed.contains("\nES en 13 and"));
    CHECK(mixed.count("-->") == 20 && !mixed.contains("ES es"));
    // Without the detector, the label decides.
    installed = false;
    CHECK(run(japanese, "eng", "en") == "English 8" && run(spanish, {}, "auto") == " 8" && knowing.detected().isEmpty());
    // Player knows who speaks what in its own transcripts. Eight lines, the last four of them a second later.
    const auto spoken = [&](const QString &language, const QList<GeneratedSubtitle::Part> &parts, const QStringList &lines) {
        const auto path = temp.filePath(QString("Spoken %1.srt").arg(++made));
        if (!writeFile(path, testSubtitles(lines))) return QByteArray("no file");
        GeneratedSubtitle own;
        own.id = path;
        own.path = own.cache = path;
        own.language = language;
        own.parts = parts;
        own.sha = QCryptographicHash::hash(readFile(path), QCryptographicHash::Sha256);
        record.rememberGenerated(own);
        QFile::remove(asked);
        QVariantMap track{{"selected", true}, {"codec", "subrip"}, {"key", path}, {"external", path}, {"lang", language}, {"generated", true}};
        if (!parts.isEmpty()) track["mixed"] = true;
        knowing.setSource(video, {track});
        knowing.start(track, language, "es", true, true);
        if (!until([&] { return !knowing.busy(); })) return QByteArray("no end");
        return readFile(asked);
    };
    // Only the English scene is left to do. It begins in the pause before its first line.
    const QStringList scenes = QStringList(5, "es") + QStringList(5, "en");
    CHECK(spoken("es", {{950, 2000, "en"}}, scenes) == "English 5" && attached.title() == "Spanish · Translated from English");
    CHECK(attached.read(attached.path).contains("\nes 5 and") && attached.read(attached.path).contains("\nES en 6 and"));
    CHECK(spoken("en", {{0, 1000, "es"}}, scenes) == "English 5");
    CHECK(spoken("en", {{0, 1000, "ja"}}, scenes) == " 10" && attached.title() == "Spanish · Translated from English and Japanese");
    CHECK(record.generatedSubtitles().value(attached.id).title() == attached.title());
    // Not a single line is there.
    CHECK(spoken("es", {{950, 1050, "en"}}, scenes).isEmpty() && knowing.error().contains("already in Spanish"));
    CHECK(spoken("es", {}, scenes).isEmpty() && !knowing.error().isEmpty());
#ifdef PLAYER_GGML_VULKAN
    // A job that fails on the GPU runs once more on the processor, and the jobs after it start there.
    qputenv("PLAYER_TEST_TRANSLATE", "gpu");
    const auto tries = temp.filePath("tries");
    qputenv("PLAYER_TEST_TRANSLATE_TRIES", tries.toUtf8());
    CHECK(run(english, "eng", "en") == "English 8" && knowing.error().isEmpty() && count == 1 && readFile(tries) == "gpu cpu ");
    CHECK(run(english, "eng", "en") == "English 8" && knowing.error().isEmpty() && readFile(tries) == "gpu cpu cpu ");
    qputenv("PLAYER_TEST_TRANSLATE", "normal");
#endif
    models.remove("index");
    CHECK(models.resolve("index").path.isEmpty() && readFile(modelFile) == "fixture");
    return 0;
}
