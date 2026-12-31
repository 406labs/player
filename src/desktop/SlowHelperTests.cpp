// Player has to go on at once when the program that creates subtitles, translates them or checks a model takes its time
// to end. Its temporary files may only go once it has ended.
#include "SimulatedHelper.h"
#include "SlowProcess.h"
#include <QSettings>
#include <QTemporaryDir>
#include <cstring>

#define MediaProcess SlowProcess
#include "TranscriptionModels.cpp"
#include "LocalTranscription.cpp"
#include "LocalTranslation.cpp"

namespace {
// The folders of jobs. Everything here keeps its temporary files in one place.
QStringList folders() {
    return QDir(QDir::tempPath()).entryList({"player-speech-*", "player-translate-*"}, QDir::Dirs);
}

struct Job {
    // Makes the stand-in for the helper wait. Without it, something else is stuck.
    QByteArray stuck;
    std::function<void()> start;
    std::function<bool()> busy, working;
};

// Leaves a job while its program is stuck. The next one has to finish while the old program still runs, and the old
// files have to stay for as long.
int leave(const Job &job, const std::function<void()> &leaving, const std::function<void()> &back, bool files) {
    qputenv("PLAYER_TEST_CREATE", job.stuck);
    job.start();
    CHECK(waitUntil(job.working, {}) && folders().size() == int(files));
    const auto old = folders();
    const auto before = MediaExtraction::ending.size();
    leaving();
    CHECK(!job.busy() && MediaExtraction::ending.size() == before + 1 && folders() == old);
    qputenv("PLAYER_TEST_CREATE", "work");
    back();
    job.start();
    CHECK(job.busy() && waitUntil([&] { return !job.busy(); }, {}));
    CHECK(MediaExtraction::ending.size() == before + 1 && folders() == old);
    SlowProcess::letKilledEnd();
    CHECK(waitUntil([&] { return MediaExtraction::ending.size() == before; }, {}) && folders().isEmpty());
    return SlowProcess::awaited;
}

int run(const QString &folder, const QString &quit) {
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, folder);
    QCoreApplication::setOrganizationName("test");
    const auto video = folder + "/Episode.mkv", stuck = folder + "/Stuck.mkv", subtitles = folder + "/Episode.en.srt", weights = folder + "/weights.bin";
    CHECK(writeFile(weights, "test") && writeFile(subtitles, "1\n00:00:00,500 --> 00:00:01,000\nHello.\n\n"));
    CHECK(QProcess::execute("ffmpeg", {"-nostdin", "-v", "error", "-f", "lavfi", "-i", "color=black:s=64x64:r=2:d=2",
        "-f", "lavfi", "-i", "aevalsrc=0.1:s=16000:d=2", "-map", "0:v", "-map", "1:a", "-c:v", "ffv1", "-c:a", "pcm_s16le", video}) == 0);
    CHECK(QFile::copy(video, stuck));
    qputenv("PLAYER_TEST_CREATE", "work");
    const auto helper = QCoreApplication::applicationFilePath();
    QNetworkAccessManager network;
    auto catalog = ModelCatalog::translation();
    catalog.models[0].bytes = 4;
    catalog.models[0].sha = QCryptographicHash::hash("test", QCryptographicHash::Sha256).toHex();
    TranscriptionModels speech(network, folder + "/speech", helper), translators(network, folder + "/translators", helper, catalog);
    speech.link("turbo", QUrl::fromLocalFile(weights));
    translators.link("index", QUrl::fromLocalFile(weights));
    CHECK(waitUntil([&] { return !speech.busy() && !translators.busy(); }, {}) && speech.error().isEmpty() && translators.error().isEmpty());

    PlaybackRecord record;
    int made = 0;
    const auto attach = [&](const GeneratedSubtitle &, bool, const auto &done) { ++made; done(true); };
    LocalTranscription transcription(speech, record, attach, helper, folder + "/transcriptions");
    LocalTranslation translation(translators, record, attach, helper, folder + "/translations");
    const QVariantMap sound{{"trackId", 1}, {"stream", 1}, {"selected", true}};
    const QVariantMap text{{"selected", true}, {"codec", "subrip"}, {"key", "source"}, {"external", subtitles}, {"lang", "eng"}};
    const auto open = [&](const QString &file) {
        transcription.setSource(file, true, 2, {sound});
        translation.setSource(file, {text});
    };
    open(video);

    const Job transcribe{"wait", [&] { transcription.start("turbo", false, "ja"); }, [&] { return transcription.busy(); }, [&] { return transcription.progress() > 0; }};
    const Job translate{"wait-translate", [&] { translation.start(text, "en", "es"); }, [&] { return translation.busy(); }, [&] { return translation.progress() > 0; }};
    if (!quit.isEmpty()) {
        // This Player quits while a program works. One ends then, the other goes on until the test says so.
        SlowProcess::holding = quit == "stuck";
        qputenv("PLAYER_TEST_CREATE", quit == "stuck" ? "work" : "wait");
        transcribe.start();
        CHECK(waitUntil(transcribe.working, {}) && folders().size() == 1);
        transcription.clear();
        MediaExtraction::removeFiles(quit == "stuck" ? 100 : patience * 1000);
        CHECK(folders().size() == (quit == "stuck" ? 1 : 0));
        return SlowProcess::awaited;
    }

    const auto nothing = [] {};
    const auto reopen = [&] { open(video); };
    CHECK(!leave(transcribe, [&] { transcription.cancel(); }, nothing, true));
    CHECK(!leave(transcribe, [&] { open(stuck); }, reopen, true));
    CHECK(!leave(transcribe, [&] { transcription.clear(); }, reopen, true));
    CHECK(!leave(translate, [&] { translation.cancel(); }, nothing, true));
    CHECK(!leave(translate, [&] { open(stuck); }, reopen, true));
    CHECK(!leave(translate, [&] { translation.clear(); }, reopen, true));
    CHECK(made == 6);
    // Checking a model needs no files.
    const auto other = folder + "/other.bin";
    CHECK(writeFile(other, "test"));
    const Job check{"wait-probe", [&] { speech.link("turbo", QUrl::fromLocalFile(other)); }, [&] { return speech.busy(); }, [&] { return speech.findChildren<WhisperProcess *>().last()->state() == QProcess::Running; }};
    CHECK(!leave(check, [&] { speech.cancel(); }, nothing, false) && speech.resolve("turbo").path == other);

    // FFmpeg, while it prepares the sound of a file.
    const Job prepare{"work", transcribe.start, transcribe.busy, [] { return SlowProcess::stuck() == 1; }};
    open(stuck);
    CHECK(!leave(prepare, [&] { transcription.cancel(); }, reopen, true));

    // Two programs are stuck on each model. The next one for a model waits for room and isn't lost, and one that still
    // waits can be cancelled.
    qputenv("PLAYER_TEST_CREATE", "wait-probe");
    for (const auto &model : {other, weights}) {
        const auto choose = [&] { speech.link("turbo", QUrl::fromLocalFile(model)); };
        for (int i = 0; i < MediaExtraction::mostEndingPerFile; ++i) {
            choose();
            CHECK(waitUntil(check.working, {}));
            speech.cancel();
        }
        choose();
        CHECK(!check.working());
        speech.cancel();
    }
    CHECK(MediaExtraction::ending.size() == 2 * MediaExtraction::mostEndingPerFile);
    qputenv("PLAYER_TEST_CREATE", "work");
    speech.link("turbo", QUrl::fromLocalFile(weights));
    CHECK(speech.busy() && !check.working());
    SlowProcess::letKilledEnd();
    CHECK(waitUntil([&] { return !speech.busy(); }, {}) && speech.resolve("turbo").path == weights && MediaExtraction::ending.isEmpty());
    return SlowProcess::awaited;
}

// A Player that quits during a job, and then the next start.
int quits(const QString &folder, const QString &how) {
    const auto notes = folder + "/notes", gate = folder + "/gate";
    CHECK(QDir().mkpath(folder));
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert("PLAYER_TEST_NOTES", notes);
    environment.insert("PLAYER_TEST_GATE", how == "stuck" ? gate : QString());
    QProcess player;
    player.setProcessEnvironment(environment);
    player.setProcessChannelMode(QProcess::ForwardedChannels);
    player.start(QCoreApplication::applicationFilePath(), {"quit", folder, how});
    CHECK(player.waitForFinished(patience * 1000) && player.exitStatus() == QProcess::NormalExit && player.exitCode() == 0);
    const auto noted = QDir(notes).entryList(QDir::Files);
    if (how != "stuck") {
        CHECK(noted.isEmpty());
        return 0;
    }
    // Its program still runs, so the files are still there.
    CHECK(noted.size() == 1);
    const auto left = QString::fromUtf8(readFile(notes + "/" + noted.first()));
    CHECK(QFileInfo::exists(left + "/audio.pcm") && writeFile(gate, {}));
    JobFolder::notes = notes;
    const bool removed = waitUntil([&] {
        JobFolder::removeAbandoned();
        return !QFileInfo::exists(left) && QDir(notes).isEmpty();
    }, {});
    JobFolder::notes.clear();
    CHECK(removed);
    return 0;
}
}

int main(int argc, char **argv) {
    if (argc > 1 && !std::strcmp(argv[1], "stuck")) return beStuck();
    int result = 0;
    {
        QCoreApplication app(argc, argv);
        const auto arguments = app.arguments();
        if (arguments.size() < 2 && qEnvironmentVariableIsSet("PLAYER_TEST_CREATE")) return simulate();
        QTemporaryDir temporary;
        const bool quitting = arguments.value(1) == "quit";
        const auto folder = quitting ? arguments.value(2) : temporary.path();
        if (quitting) JobFolder::notes = qEnvironmentVariable("PLAYER_TEST_NOTES");
        if (!temporary.isValid() || !useTemporaryFolder(folder + "/temporary")) return 1;
        result = run(folder, quitting ? arguments.value(3) : QString());
        qunsetenv("PLAYER_TEST_CREATE");
        if (!result && !quitting) result = quits(folder + "/ends", "ends") || quits(folder + "/stuck", "stuck");
    }
    // Quitting must not wait for a program that may never end.
    if (SlowProcess::awaited) {
        qCritical("Player waited for %d programs", SlowProcess::awaited.load());
        result = 1;
    }
    return result;
}
#include "moc_WhisperProcess.cpp"
#include "moc_TranscriptionModels.cpp"
#include "moc_LocalTranscription.cpp"
#include "moc_LocalTranslation.cpp"
