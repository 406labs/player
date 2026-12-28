#pragma once
#include "MediaProcess.h"
#include "ProcessPriority.h"
#include "WhisperProtocol.h"

namespace WhisperProtocol {
// Stage files can be removed only after their last reader has exited.
inline void reap(MediaProcess *process, QObject *receiver) {
    if (!process) return;
    process->disconnect(receiver);
    if (process->state() != QProcess::NotRunning) {
        process->kill();
        process->waitForFinished(-1);
    }
    process->deleteLater();
}
}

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
    void run(const QString &path, const QJsonObject &request) {
        start(path, QStringList{}, QIODevice::ReadWrite);
        if (state() == QProcess::NotRunning) return;
        // It starts working once it has read what to do. A video may be playing meanwhile.
        ProcessPriority::lower(processId());
        write(QJsonDocument(request).toJson(QJsonDocument::Compact));
        closeWriteChannel();
    }
    WhisperProtocol::Reader events;
signals:
    void updated();
    void complete(const QString &error);
private:
    bool valid = true;
    void drain() {
        const auto data = readAllStandardOutput();
        if (!valid || data.isEmpty()) return;
        valid = events.feed(data);
        if (!valid) kill();
        else emit updated();
    }
};
