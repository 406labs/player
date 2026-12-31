#pragma once
#include "MediaExtraction.h"
#include "ProcessPriority.h"
#include "WhisperProtocol.h"

// A fresh pipe and parser per invocation. A final event is provisional until
// the process has exited normally and the whole stream has been checked.
class WhisperProcess final : public MediaProcess {
    Q_OBJECT
public:
    explicit WhisperProcess(QObject *parent) : MediaProcess(parent) {
        setStandardErrorFile(MediaProcess::nullDevice());
        connect(this, &MediaProcess::readyReadStandardOutput, this, &WhisperProcess::drain);
        connect(this, &MediaProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) emit complete("missing");
        });
        connect(this, &MediaProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
            drain();
            if (status != QProcess::NormalExit || !valid || !events.finished()) emit complete("process");
            else if (!events.error.isEmpty()) emit complete(events.error);
            else emit complete(code == 0 ? QString() : QString("process"));
        });
    }
    void run(const QString &path, QJsonObject request) {
        // After the GPU failed a job, the jobs after it go straight to the processor.
        if (gpuFailed()) request["cpu"] = true;
        cpu = request["cpu"].toBool();
        MediaExtraction::whenRoom(this, request["model"].toString(), [this, path, request] {
            start(path, QStringList{}, QIODevice::ReadWrite);
            if (state() == QProcess::NotRunning) return;
            // It starts working once it has read what to do. A video may be playing meanwhile.
            ProcessPriority::lower(processId());
            write(QJsonDocument(request).toJson(QJsonDocument::Compact));
            closeWriteChannel();
        });
    }
    WhisperProtocol::Reader events;
    // Whether a failed job may have failed because of the GPU, its driver or its memory, and
    // should run once more on the processor. The helper ends with one of these, or crashes.
    bool retryOnCpu(const QString &error) {
        static const QStringList causes{"process", "backend", "memory", "decode"};
        if (cpu || events.backend == "cpu" || !causes.contains(error)) return false;
        gpuFailed() = true;
        return true;
    }
    static bool &gpuFailed() {
        static bool failed = false;
        return failed;
    }
signals:
    void updated();
    void complete(const QString &error);
private:
    bool valid = true, cpu = false;
    void drain() {
        const auto data = readAllStandardOutput();
        if (!valid || data.isEmpty()) return;
        valid = events.feed(data);
        if (!valid) kill();
        else emit updated();
    }
};
