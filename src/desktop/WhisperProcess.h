#pragma once
#include "WhisperProtocol.h"
#include <QProcess>

namespace WhisperProtocol {
// Stage files can be removed only after their last reader has exited.
inline void reap(QProcess *process, QObject *receiver) {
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
class WhisperProcess final : public QProcess {
    Q_OBJECT
public:
    explicit WhisperProcess(QObject *parent) : QProcess(parent) {
        setStandardErrorFile(QProcess::nullDevice());
        connect(this, &QProcess::readyReadStandardOutput, this, &WhisperProcess::drain);
        connect(this, &QProcess::errorOccurred, this, [this](ProcessError error) {
            if (error == FailedToStart) emit complete("missing");
        });
        connect(this, &QProcess::finished, this, [this](int code, ExitStatus status) {
            drain();
            if (status != NormalExit || !valid || !events.finished()) emit complete("process");
            else if (!events.error.isEmpty()) emit complete(events.error);
            else emit complete(code == 0 ? QString() : QString("process"));
        });
    }
    void run(const QString &path, const QJsonObject &request) {
        start(path, QStringList{});
        if (state() == NotRunning) return;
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
