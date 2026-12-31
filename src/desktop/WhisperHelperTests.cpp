#include "WhisperProtocol.h"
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
    const auto probe = [&](QByteArray request, const QString &expected, const QString &variants = {}) {
        QProcess child;
        child.setWorkingDirectory(dir.path());
        if (!variants.isNull()) {
            auto environment = QProcessEnvironment::systemEnvironment();
            environment.insert("PLAYER_GGML_CPU_DIR", variants);
            child.setProcessEnvironment(environment);
        }
        child.start(app.arguments().at(1), QStringList{});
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
    const auto version = [&](const QString &variants) {
        QProcess child;
        auto environment = QProcessEnvironment::systemEnvironment();
        if (!variants.isNull()) environment.insert("PLAYER_GGML_CPU_DIR", variants);
        child.setProcessEnvironment(environment);
        child.start(app.arguments().at(1), QStringList{"--version"});
        child.waitForFinished(30000);
        return std::tuple{child.exitStatus() == QProcess::NormalExit ? child.exitCode() : -1,
                          QString::fromUtf8(child.readAllStandardOutput()).trimmed(),
                          QString::fromUtf8(child.readAllStandardError())};
    };
    static const QRegularExpression named(R"(^Player Whisper .+ \(CPU: ([A-Z0-9_ ]+)\)$)");
    const auto [code, printed, problem] = version({});
    CHECK(code == 0 && named.match(printed).hasMatch());
#ifdef PLAYER_GGML_VARIANTS
    // A broken install without its variants fails clearly instead of running without a CPU.
    QTemporaryDir empty;
    const auto [missingCode, missingOut, missingErr] = version(empty.path());
    CHECK(missingCode == 1 && missingErr.contains("No CPU backend"));
    // Player tells the user to reinstall, instead of blaming their model.
    CHECK(probe(R"({"action":"probe","model":"missing.bin"})", "missing", empty.path()));
    // A processor that only runs the baseline still works.
    QTemporaryDir baseline;
    const auto variants = QDir(QFileInfo(app.arguments().at(1)).dir().filePath("whisper-cpu"));
    const auto x64 = variants.entryList({"*ggml-cpu-x64.*"}, QDir::Files);
    CHECK(x64.size() == 1 && QFile::copy(variants.filePath(x64.first()), QDir(baseline.path()).filePath(x64.first())));
    const auto [baseCode, baseOut, baseErr] = version(baseline.path());
    CHECK(baseCode == 0 && named.match(baseOut).hasMatch() && !named.match(baseOut).captured(1).contains("AVX2"));
#ifdef Q_OS_LINUX
    // The build itself has no AVX2, so seeing it means a faster variant loaded.
    QFile cpuinfo("/proc/cpuinfo");
    if (cpuinfo.open(QFile::ReadOnly) && cpuinfo.readAll().contains(" avx2"))
        CHECK(named.match(printed).captured(1).split(' ').contains("AVX2"));
#endif
#endif
    CHECK(probe("bad json\n", "request"));
    CHECK(probe(R"({"action":"probe","model":"missing.bin"})", "model"));
    QFile bad(dir.filePath("invalid.bin"));
    CHECK(bad.open(QFile::WriteOnly) && bad.write("not a model") > 0);
    bad.close();
    CHECK(probe(R"({"action":"probe","model":"invalid.bin"})", "model"));
    WhisperProtocol::Reader reader;
    CHECK(reader.feed("{\"event\":\"prog") && !reader.finished());
    CHECK(reader.feed("ress\",\"pass\":1,\"percent\":25}\n") && reader.percent == 25 && reader.pass == 1);
    CHECK(reader.progress(false) == .25 && reader.progress(true) == .125);
    CHECK(reader.feed("{\"event\":\"progress\",\"pass\":2,\"percent\":0}\n") && reader.progress(true) == .5);
    CHECK(reader.feed("{\"event\":\"progress\",\"pass\":2,\"percent\":100}\n") && reader.progress(true) == 1);
    CHECK(reader.speakers < 0 && reader.feed("{\"event\":\"speakers\",\"percent\":40}\n") && reader.speakers == 40);
    CHECK(reader.feed("{\"event\":\"done\",\"language\":\"ja\"}\r\n") && reader.finished() && reader.language == "ja");
    CHECK(!reader.feed("{\"event\":\"done\"}\n"));
    for (const QByteArray &line : QList<QByteArray>{"[1]\n", "oops\n", "{\"event\":\"unknown\"}\n",
            "{\"event\":\"progress\",\"pass\":1,\"percent\":101}\n",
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
