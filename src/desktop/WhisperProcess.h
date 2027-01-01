#pragma once
#include "MediaExtraction.h"
#include "ProcessPriority.h"
#include "WhisperProtocol.h"
#include <QElapsedTimer>
#ifndef Q_OS_MACOS
#include <QProcessEnvironment>
#endif
#include <QTimer>

// A fresh pipe and parser per invocation. A final event is provisional until
// the process has exited normally and the whole stream has been checked.
class WhisperProcess final : public MediaProcess {
    Q_OBJECT
public:
#ifndef Q_OS_MACOS
    // How long a waiting thread of an engine stays awake before it sleeps: the same everywhere, roughly 10 to 40 µs.
    // Shorter is slower on an idle computer, longer is slower while other programs are busy.
#ifdef Q_OS_WIN
    static constexpr auto openMpWait = "20us";
#elif defined(Q_PROCESSOR_X86)
    // GCC's OpenMP counts rounds instead of time. On x86 every round has a pause, elsewhere it has none.
    static constexpr auto openMpWait = "1000";
#else
    static constexpr auto openMpWait = "30000";
#endif
#endif
    explicit WhisperProcess(QObject *parent) : MediaProcess(parent) {
        setStandardErrorFile(MediaProcess::nullDevice());
#ifndef Q_OS_MACOS
        // After every step, the engines' threads wait for each other. A waiting thread first keeps its
        // processor busy and only then goes to sleep. While another program is busy, that takes the time
        // the last thread needs, and the job almost stops. With these settings it sleeps much sooner, but not
        // at once, which would be slower on an idle computer.
        // OpenMP reads them when the helper starts, so Player sets them, and only for the helper.
        auto environment = QProcessEnvironment::systemEnvironment();
#ifdef Q_OS_WIN
        environment.insert("KMP_BLOCKTIME", openMpWait);
        // Or it offers its processor to other programs a thousand times first, and waits for each of them.
        environment.insert("KMP_USE_YIELD", "0");
#else
        environment.insert("GOMP_SPINCOUNT", openMpWait);
#endif
        setProcessEnvironment(environment);
#endif
        connect(this, &MediaProcess::readyReadStandardOutput, this, &WhisperProcess::drain);
        connect(this, &MediaProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) emit complete("missing");
        });
        connect(this, &MediaProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
            stall.stop();
            drain();
            if (status != QProcess::NormalExit || !valid || !events.finished()) emit complete("process");
            else if (!events.error.isEmpty()) emit complete(events.error);
            else emit complete(code == 0 ? QString() : QString("process"));
        });
        // A GPU driver that stops answering never lets the helper end.
        stall.setSingleShot(true);
        connect(&stall, &QTimer::timeout, this, [this] { kill(); });
    }
    void run(const QString &path, QJsonObject request) {
#ifdef PLAYER_GGML_VULKAN
        // After the GPU failed a job, the jobs after it go straight to the processor.
        if (gpuFailed()) request["cpu"] = true;
#endif
        cpu = request["cpu"].toBool();
        // Checking a model never uses the GPU, and a large one on a slow drive takes its time.
        probe = request["action"] == "probe";
        MediaExtraction::whenRoom(this, request["model"].toString(), [this, path, request] {
            start(path, QStringList{}, QIODevice::ReadWrite);
            if (state() == QProcess::NotRunning) return;
            // It starts working once it has read what to do. A video may be playing meanwhile.
            ProcessPriority::lower(processId());
            write(QJsonDocument(request).toJson(QJsonDocument::Compact));
            closeWriteChannel();
            clock.start();
            watch();
        });
    }
    WhisperProtocol::Reader events;
    // Whether a failed job may have failed because of the GPU, its driver or its memory, and
    // should run once more on the processor. That's a Vulkan job that ends with one of these,
    // crashes or stops answering, also while it opens the driver. Macs keep Metal.
    bool retryOnCpu(const QString &error) {
#ifdef PLAYER_GGML_VULKAN
        static const QStringList causes{"process", "backend", "memory", "decode"};
        if (cpu || events.backend == "cpu" || !causes.contains(error)) return false;
        gpuFailed() = true;
        return true;
#else
        (void)error;
        return false;
#endif
    }
    // How long the helper has run, in seconds.
    double seconds() const { return clock.isValid() ? clock.elapsed() / 1000. : 0; }
    static bool &gpuFailed() {
        static bool failed = false;
        return failed;
    }
    // How long a job that may run on the GPU can go without a word, in milliseconds: before it's
    // ready, which includes compiling the GPU's shaders the first time, and after.
    struct Patience { int start = 10 * 60 * 1000, quiet = 5 * 60 * 1000; };
    static Patience &patience() {
        static Patience limits;
        return limits;
    }
signals:
    void updated();
    void complete(const QString &error);
private:
    bool valid = true, cpu = false, probe = false;
    QTimer stall{this};
    QElapsedTimer clock;
    void watch() {
#ifdef PLAYER_GGML_VULKAN
        if (cpu || probe || events.backend == "cpu") stall.stop();
        else stall.start(events.backend.isEmpty() ? patience().start : patience().quiet);
#endif
    }
    void drain() {
        const auto data = readAllStandardOutput();
        if (!valid || data.isEmpty()) return;
        valid = events.feed(data);
        if (!valid) {
            kill();
            return;
        }
#ifdef PLAYER_GGML_VULKAN
        // The helper couldn't use the GPU and went on with the processor. So would the next jobs.
        if (events.fallback) gpuFailed() = true;
#endif
        if (state() != QProcess::NotRunning) watch();
        emit updated();
    }
};
