#include "WhisperProtocol.h"
#include "CpuFeatures.h"
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QDir>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <tuple>

#define CHECK(test) do { if (!(test)) { qCritical("Failure at %d: %s", __LINE__, #test); return 1; } } while (0)

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    CHECK(app.arguments().size() == 2);
    QTemporaryDir dir;
    CHECK(dir.isValid());
    const auto helper = app.arguments().at(1);
    const auto probe = [&](QByteArray request, const QString &expected, const QString &program = {}) {
        QProcess child;
        child.setWorkingDirectory(dir.path());
        child.start(program.isEmpty() ? helper : program, QStringList{});
        if (!child.waitForStarted()) return false;
        child.write(request);
        child.closeWriteChannel();
        if (!child.waitForFinished(10000) || child.exitStatus() != QProcess::NormalExit || child.exitCode() == 0)
            return false;
        WhisperProtocol::Reader reader;
        return reader.feed(child.readAllStandardOutput()) && reader.finished() && reader.error == expected &&
               !QFile::exists(dir.filePath("result.srt"));
    };
    // --version names the CPU features the engine runs with, so a report says which code ran.
    const auto version = [&](const QString &program) {
        QProcess child;
        child.start(program, QStringList{"--version"});
        child.waitForFinished(30000);
        return std::tuple{child.exitStatus() == QProcess::NormalExit ? child.exitCode() : -1,
                          QString::fromUtf8(child.readAllStandardOutput()).trimmed(),
                          QString::fromUtf8(child.readAllStandardError())};
    };
    static const QRegularExpression named(R"(^Player Whisper .+ \(CPU: ([A-Z0-9_ ]+)(; GPU: .+)?\)$)");
    const auto [code, printed, problem] = version(helper);
    CHECK(code == 0 && named.match(printed).hasMatch());
#ifndef Q_OS_MACOS
    // Without OpenMP, a job almost stops while another program is busy.
    CHECK(named.match(printed).captured(1).split(' ').contains("OPENMP"));
#endif

    // The choice checks what the system saves, not just what the processor reports.
    using namespace CpuFeatures;
    QStringList all;
    for (const auto &variant : variants) all << QString::fromLatin1(variant.name);
    Cpuid modern;
    modern.leaf1Ecx = 1u << 20 | 1u << 27 | 1u << 28 | 1u << 29 | 1u << 12; // SSE4.2, OSXSAVE, AVX, F16C, FMA
    modern.leaf7Ebx = 1u << 5 | 1u << 8 | 1u << 16 | 1u << 17 | 1u << 28 | 1u << 30 | 1u << 31; // AVX2, BMI2, AVX-512
    modern.leaf7Ecx = 1u << 1 | 1u << 11;                                                  // VBMI, VNNI
    modern.leaf7Edx = 1u << 24 | 1u << 25;                                                 // AMX tiles, int8
    modern.leaf7Sub1Eax = 1u << 4 | 1u << 5;                                               // AVX-VNNI, BF16
    modern.xcr0 = 0x600E7;
    modern.tilesAllowed = true;
    CHECK(choose(all, features(modern)) == "sapphirerapids");
    auto noOsxsave = modern;
    noOsxsave.leaf1Ecx &= ~(1u << 27);
    noOsxsave.xcr0 = 0;
    CHECK(choose(all, features(noOsxsave)) == "sse42");
    auto noTiles = modern;
    noTiles.leaf7Edx &= ~(1u << 24);
    CHECK(choose(all, features(noTiles)) == "zen4");
    auto tilesNotSaved = modern;
    tilesNotSaved.xcr0 = 0xE7;
    CHECK(choose(all, features(tilesNotSaved)) == "zen4");
    auto tilesRefused = modern;
    tilesRefused.tilesAllowed = false;
    CHECK(choose(all, features(tilesRefused)) == "zen4");
    auto noZmm = modern;
    noZmm.xcr0 = 0x7;
    CHECK(choose(all, features(noZmm)) == "alderlake");
    auto noBmi2 = noZmm;
    noBmi2.leaf7Ebx &= ~(1u << 8);
    noBmi2.leaf7Sub1Eax = 0;
    CHECK(choose(all, features(noBmi2)) == "piledriver");
    CHECK(choose({"x64"}, features(modern)) == "x64" && choose({"haswell"}, 0).isEmpty());

#ifdef PLAYER_GGML_VARIANTS
    // A copy of the helper with only some of its variants, as a broken install or an older
    // processor would see them. The copy finds its libraries where the build put them.
    QTemporaryDir copies;
    const QDir built = QFileInfo(helper).dir();
    const auto copy = [&](const QString &name, const QStringList &keep) {
        const QDir to(QDir(copies.path()).filePath(name));
        QDir().mkpath(to.path());
        QFile::copy(helper, to.filePath(QFileInfo(helper).fileName()));
#ifdef Q_OS_WIN
        for (const auto &library : built.entryList({"*.dll"}, QDir::Files)) QFile::copy(built.filePath(library), to.filePath(library));
#endif
        if (!keep.isEmpty()) to.mkpath("whisper-cpu");
        const QDir from(built.filePath("whisper-cpu"));
        for (const auto &variant : keep)
            for (const auto &file : from.entryList({"*ggml-cpu-" + variant + ".*"}, QDir::Files))
                QFile::copy(from.filePath(file), to.filePath("whisper-cpu/" + file));
        return to.filePath(QFileInfo(helper).fileName());
    };
    // A broken install without its variants fails clearly instead of running without a CPU, and
    // Player asks to reinstall instead of blaming the model.
    const auto bare = copy("bare", {});
    const auto [missingCode, missingOut, missingErr] = version(bare);
    CHECK(missingCode == 1 && missingErr.contains("No CPU backend"));
    CHECK(probe(R"({"action":"probe","model":"missing.bin"})", "missing", bare));
    // A processor that only runs the baseline still works.
    const auto [baseCode, baseOut, baseErr] = version(copy("baseline", {"x64"}));
    CHECK(baseCode == 0 && named.match(baseOut).hasMatch() && !named.match(baseOut).captured(1).contains("AVX2"));
    // The build itself has no AVX2, so where every Haswell instruction runs, seeing AVX2 means a
    // faster variant loaded.
    if ((detect() & Haswell) == Haswell) CHECK(named.match(printed).captured(1).split(' ').contains("AVX2"));
#endif
#ifdef PLAYER_GGML_VULKAN
    // The GPU code is one more library. Without it the jobs stay on the processor.
#ifdef Q_OS_WIN
    CHECK(QFile::exists(built.filePath("whisper-gpu/ggml-vulkan.dll")));
#else
    CHECK(QFile::exists(built.filePath("whisper-gpu/libggml-vulkan.so")));
#endif
    CHECK(named.match(baseOut).captured(2) == "; GPU: none");
#endif
    CHECK(probe("bad json\n", "request"));
    CHECK(probe(R"({"action":"probe","model":"missing.bin"})", "model"));
    QFile bad(dir.filePath("invalid.bin"));
    CHECK(bad.open(QFile::WriteOnly) && bad.write("not a model") > 0);
    bad.close();
    CHECK(probe(R"({"action":"probe","model":"invalid.bin"})", "model"));
    WhisperProtocol::Reader ready;
    CHECK(ready.feed(QByteArray(R"({"event":"ready","family":"base","backend":")") + WhisperProtocol::gpu + "\"}\n"));
    CHECK(!WhisperProtocol::Reader().feed(R"({"event":"ready","family":"base","backend":"other"})" "\n"));
    WhisperProtocol::Reader reader;
    CHECK(reader.feed("{\"event\":\"prog") && !reader.finished());
    CHECK(reader.feed("ress\",\"pass\":1,\"percent\":25}\n") && reader.percent == 25 && reader.pass == 1);
    CHECK(reader.progress(false) == .25 && reader.progress(true) == .125);
    CHECK(reader.feed("{\"event\":\"progress\",\"pass\":2,\"percent\":0}\n") && reader.progress(true) == .5);
    CHECK(reader.feed("{\"event\":\"progress\",\"pass\":2,\"percent\":100}\n") && reader.progress(true) == 1);
    CHECK(reader.speakers < 0 && reader.feed("{\"event\":\"speakers\",\"percent\":40}\n") && reader.speakers == 40);
    CHECK(reader.checking < 0 && reader.feed("{\"event\":\"checking\",\"percent\":7}\n") && reader.checking == 7);
    CHECK(reader.parts < 0 && reader.feed("{\"event\":\"part\",\"language\":\"es\",\"percent\":30}\n") && reader.parts == 30 && reader.part == "es");
    CHECK(reader.feed("{\"event\":\"done\",\"language\":\"ja\",\"others\":[\"es\"]}\r\n") && reader.finished() && reader.language == "ja");
    CHECK(reader.others == QStringList{"es"});
    CHECK(!reader.feed("{\"event\":\"done\"}\n"));
    for (const QByteArray &line : QList<QByteArray>{"[1]\n", "oops\n", "{\"event\":\"unknown\"}\n",
            "{\"event\":\"progress\",\"pass\":1,\"percent\":101}\n",
            "{\"event\":\"checking\",\"percent\":10}\n", "{\"event\":\"part\",\"language\":\"es\",\"percent\":10}\n",
            "{\"event\":\"progress\",\"pass\":1,\"percent\":1}\n{\"event\":\"part\",\"percent\":10}\n",
            "{\"event\":\"speakers\",\"percent\":10}\n", QByteArray(20000, 'x')}) {
        WhisperProtocol::Reader invalid;
        CHECK(!invalid.feed(line));
    }
    QProcess pending;
    pending.setWorkingDirectory(dir.path());
    pending.start(app.arguments().at(1), QStringList{});
    CHECK(pending.waitForStarted());
    pending.kill();
    CHECK(pending.waitForFinished() && !QFile::exists(dir.filePath("result.srt")));
    return 0;
}
