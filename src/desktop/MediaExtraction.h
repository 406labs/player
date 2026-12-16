#pragma once
#include <QCoreApplication>
#include <QFileInfo>
#include <QProcess>
#include <QTimer>
#include <QVariant>

namespace MediaExtraction {
inline QVariantMap selectedTrack(const QVariantList &tracks) {
    for (const auto &item : tracks)
        if (item.toMap()["selected"].toBool()) return item.toMap();
    return {};
}

inline QStringList input(const QString &media, const QVariantMap &track, bool audio) {
    const auto external = track["external"].toString();
    const auto source = external.isEmpty() ? media : external;
    const int stream = track.value("stream", -1).toInt();
    if (!QFileInfo(source).isFile() || (external.isEmpty() && stream < 0)) return {};
    return {"-i", source, "-map", external.isEmpty() ? QString("0:%1").arg(stream) : audio ? "0:a:0" : "0:s:0"};
}

inline void stop(QProcess *&process) {
    if (!process) return;
    process->disconnect();
    if (process->state() != QProcess::NotRunning) {
        // A Loader may destroy its item before the child reports termination.
        process->setParent(QCoreApplication::instance());
        QObject::connect(process, &QProcess::finished, process, &QObject::deleteLater);
        QObject::connect(process, &QProcess::errorOccurred, process, [process](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) process->deleteLater();
        });
        process->kill();
    } else process->deleteLater();
    process = nullptr;
}

// One bounded, cancellable child for each source. Disconnected completions cannot
// publish old results after a file/track change.
template<typename Done>
void extract(QObject *owner, QProcess *&slot, const QStringList &args, Done done, int timeoutMs = 45000) {
    stop(slot);
    auto *task = slot = new QProcess(owner);
    auto finish = [task, &slot, done](bool ok) {
        slot = nullptr;
        task->disconnect();
        task->deleteLater();
        done(ok ? task->readAllStandardOutput() : QByteArray());
    };
    task->setStandardErrorFile(QProcess::nullDevice());
    QObject::connect(task, &QProcess::errorOccurred, owner, [finish](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) finish(false);
    });
    QObject::connect(task, &QProcess::finished, owner, [finish](int code, QProcess::ExitStatus status) {
        finish(code == 0 && status == QProcess::NormalExit);
    });
    QObject::connect(task, &QProcess::readyReadStandardOutput, task, [task] {
        if (task->bytesAvailable() > 24 * 1024 * 1024) task->kill();
    });
    QTimer::singleShot(timeoutMs, task, [task] { if (task->state() != QProcess::NotRunning) task->kill(); });
    task->start("ffmpeg", QStringList{"-nostdin", "-v", "error", "-threads", "1", "-protocol_whitelist", "file,pipe"} + args);
}
}
