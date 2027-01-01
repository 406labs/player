// The helpers' threads must not wait long for each other, or a job almost stops while another program is busy.
// OpenMP ignores a setting that it doesn't know or can't read, and nothing else would show it. So this asks the
// library itself which settings a program has that was started like a helper.
#include "TestWait.h"
#include "WhisperProcess.h"
#include <QFile>
#include <QTemporaryDir>
#include <cstdio>
#include <omp.h>

#define CHECK(test) do { if (!(test)) { qCritical("Failure at %d: %s", __LINE__, #test); return 1; } } while (0)

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const auto mode = qgetenv("PLAYER_TEST_OPENMP");
    // The library prints its settings when it starts.
    if (mode == "library") return omp_get_max_threads() > 0 ? 0 : 1;
    const auto self = QCoreApplication::applicationFilePath();
    // Stands in for a helper. Player ignores what those print as errors, so this keeps it in a file.
    if (mode == "helper") {
        QFile input;
        CHECK(input.open(stdin, QFile::ReadOnly));
        input.readAll();
        qputenv("PLAYER_TEST_OPENMP", "library");
        qputenv("OMP_DISPLAY_ENV", "VERBOSE");
        QProcess library;
        library.setStandardErrorFile(qEnvironmentVariable("PLAYER_TEST_OPENMP_SETTINGS"));
        library.start(self, QStringList{});
        CHECK(library.waitForFinished(patience * 1000) && library.exitStatus() == QProcess::NormalExit && library.exitCode() == 0);
        std::puts(R"({"event":"ready","backend":"cpu","family":"base"})");
        std::puts(R"({"event":"done","digest":"0"})");
        return 0;
    }
    QTemporaryDir dir;
    CHECK(dir.isValid());
    const auto settings = dir.filePath("settings");
    qputenv("PLAYER_TEST_OPENMP", "helper");
    qputenv("PLAYER_TEST_OPENMP_SETTINGS", QFile::encodeName(settings));
    // Player's own values count, whatever the system has.
    for (const char *name : {"GOMP_SPINCOUNT", "KMP_BLOCKTIME"}) qputenv(name, "infinite");
    qputenv("KMP_USE_YIELD", "1");
    WhisperProcess helper(nullptr);
    QString result = "none";
    QObject::connect(&helper, &WhisperProcess::complete, [&](const QString &error) { result = error; });
    helper.run(self, QJsonObject{{"action", "probe"}, {"model", self}});
    CHECK(waitUntil([&] { return result != "none"; }, {}) && result.isEmpty());
    QFile file(settings);
    CHECK(file.open(QFile::ReadOnly));
    const auto printed = QString::fromUtf8(file.readAll());
    const auto has = [&](const QString &setting) {
        if (printed.contains(setting)) return true;
        qCritical().noquote() << "OpenMP doesn't have" << setting << "but:\n" << printed;
        return false;
    };
#ifdef Q_OS_WIN
    CHECK(has(QString("KMP_BLOCKTIME='%1").arg(WhisperProcess::openMpWait)) && has("KMP_USE_YIELD='0'"));
#else
    CHECK(has(QString("GOMP_SPINCOUNT = '%1'").arg(WhisperProcess::openMpWait)));
#endif
    // The program itself keeps what it had.
    CHECK(qgetenv("GOMP_SPINCOUNT") == "infinite" && qgetenv("KMP_BLOCKTIME") == "infinite");
    return 0;
}
