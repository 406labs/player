#pragma once
// Stands in for the transcription and translation helpers in tests, which start themselves with it.
#include "TestWait.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QThread>
#include <cstdio>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#else
#include <sys/resource.h>
#endif

#define CHECK(test) do { if (!(test)) { qCritical("Failure at %d: %s", __LINE__, #test); return 1; } } while (0)

namespace {
QByteArray readFile(const QString &path) {
    QFile file(path);
    return file.open(QFile::ReadOnly) ? file.readAll() : QByteArray{};
}

bool writeFile(const QString &path, const QByteArray &data) {
    QFile file(path);
    return file.open(QFile::WriteOnly) && file.write(data) == data.size();
}

// Makes this empty folder the one for temporary files, so a test can tell what was left there.
// Windows ignores TMP for programs that run as the system account, and reads SystemTemp instead.
bool useTemporaryFolder(const QString &path) {
    for (const char *name : {"TMPDIR", "TMP", "TEMP", "SystemTemp"}) qputenv(name, QFile::encodeName(path));
    return QDir().mkdir(path) && QFileInfo(QDir::tempPath()) == QFileInfo(path);
}

// Whether everything else goes before this program.
bool lowPriority() {
#ifdef Q_OS_WIN
    return GetPriorityClass(GetCurrentProcess()) == BELOW_NORMAL_PRIORITY_CLASS;
#else
    return getpriority(PRIO_PROCESS, 0) >= 10;
#endif
}

// PLAYER_TEST_CREATE says what to do.
int simulate() {
    QFile input;
    CHECK(input.open(stdin, QFile::ReadOnly));
    const auto job = QJsonDocument::fromJson(input.readAll()).object();
    const auto mode = qgetenv("PLAYER_TEST_CREATE");
    if (const auto report = qEnvironmentVariable("PLAYER_TEST_PRIORITY"); !report.isEmpty() && job["action"] != "probe")
        CHECK(writeFile(report, lowPriority() ? "low" : "normal"));
    const auto digest = QCryptographicHash::hash(readFile(job["model"].toString()), QCryptographicHash::Sha256).toHex();
    const bool translate = job["action"] == "translate";
    // A graphics driver that takes a while to start, then crashes.
    const bool gpu = translate && mode == "gpu-translate" && !job["cpu"].toBool();
    std::printf("{\"event\":\"ready\",\"backend\":\"%s\",\"family\":\"%s\"}\n", gpu ? "vulkan" : "cpu",
                qPrintable(translate ? QStringLiteral("index") : job["family"].toString("turbo")));
    if (job["action"] == "probe") {
        if (mode == "wait-probe") QThread::sleep(beyondPatience);
        std::printf("{\"event\":\"done\",\"digest\":\"%s\"}\n", digest.constData());
        return 0;
    }
    // Says that a job started, for tests that count them.
    if (const auto log = qEnvironmentVariable("PLAYER_TEST_LOG"); !log.isEmpty()) {
        QFile file(log);
        CHECK(file.open(QFile::Append) && file.write(translate ? "t" : "w") == 1);
    }
    if (gpu) {
        std::fflush(stdout);
        QThread::msleep(1000);
        std::puts(R"({"event":"progress","pass":1,"percent":20})");
        std::fflush(stdout);
        QThread::msleep(300);
        return 1;
    }
    std::puts(R"({"event":"progress","pass":1,"percent":20})");
    // The second line is in Spanish.
    const bool others = !translate && mode.startsWith("mixed") && job["several"].toBool();
    if (others) std::puts("{\"event\":\"checking\",\"percent\":50}\n{\"event\":\"part\",\"language\":\"es\",\"percent\":40}");
    std::fflush(stdout);
    if (translate ? mode.endsWith("wait-translate") : mode == "wait") QThread::sleep(beyondPatience);
    // Holds the job until the test says so.
    if (const auto gate = qEnvironmentVariable(translate ? "PLAYER_TEST_TRANSLATE_GATE" : "PLAYER_TEST_GATE"); !gate.isEmpty())
        for (int i = 0; i < patience * 100 && !QFile::exists(gate); ++i) QThread::msleep(10);
    if (translate) {
        if (mode.endsWith("fail-translate")) {
            std::puts(R"({"event":"error","reason":"decode"})");
            return 1;
        }
        QJsonArray rows;
        const auto source = QJsonDocument::fromJson(readFile(job["source"].toString())).array();
        for (const auto &cue : source) {
            QJsonArray row;
            for (const auto &part : cue.toArray()) row.append(job["from"].toString() + ">" + job["to"].toString() + " " + part.toString());
            rows.append(row);
        }
        CHECK(writeFile(job["destination"].toString(), QJsonDocument(rows).toJson()));
        std::printf("{\"event\":\"done\",\"warning\":false,\"digest\":\"%s\"}\n", digest.constData());
        return 0;
    }
    if (mode == "unsure" && job["language"] == "auto") {
        std::puts(R"({"event":"error","reason":"language","likely":"ja"})");
        return 1;
    }
    if (others) {
        // Each step comes on its own, and the last one twice, as when the parts didn't work out.
        for (const char *step : {R"("part","language":"es","percent":90)", R"("speakers","percent":80)", R"("speakers","percent":10)"}) {
            std::printf("{\"event\":%s}\n", step);
            std::fflush(stdout);
            QThread::msleep(50);
        }
        CHECK(writeFile("result.srt", "1\n00:00:00,500 --> 00:00:01,000\nTest.\n\n2\n00:00:01,200 --> 00:00:01,700\nPrueba.\n\n"));
        CHECK(writeFile("languages.json", R"([[1100,1800,"es"]])"));
        std::printf("{\"event\":\"done\",\"language\":\"%s\",\"others\":[\"es\"]}\n", qPrintable(job["language"].toString()));
        return 0;
    }
    CHECK(writeFile("result.srt", "1\n00:00:00,500 --> 00:00:01,000\nTest.\n\n"));
    // Unless someone insists on a language, the label only says where to start.
    const bool other = job["language"] == "auto" || (mode == "mislabeled" && job["several"].toBool());
    const auto language = other ? QStringLiteral("es") : job["language"].toString();
    std::printf("{\"event\":\"done\",\"language\":\"%s\"}\n", qPrintable(language));
    return 0;
}
}
