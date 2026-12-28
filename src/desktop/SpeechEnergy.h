#pragma once
#include "DriftDetect.h"
#include "MediaExtraction.h"
#include <functional>
#include <memory>

namespace SpeechEnergy {
// Streams an audio track through a speech band filter and keeps one power value per 25 ms,
// so that a feature-length film never sits in memory as samples. `done` gets the frames, or
// false when too little of the track could be read. Returns false when the track isn't local.
inline bool listen(QObject *owner, MediaProcess *&listener, const QString &media, const QVariantMap &track,
                   double startTime, std::function<void(bool, const QList<float> &)> done) {
    using namespace MediaExtraction;
    const auto args = input(media, track, true);
    if (args.isEmpty()) return false;
    auto energy = std::make_shared<DriftDetect::Energy>();
    auto *process = listener = new MediaProcess(owner);
    process->setStandardErrorFile(MediaProcess::nullDevice());
    auto *slot = &listener;
    auto finish = [slot, process, energy, done](bool ok) {
        if (*slot == process) *slot = nullptr;
        process->disconnect();
        process->deleteLater();
        energy->feed(process->readAllStandardOutput());
        const auto decibels = energy->decibels();
        done(ok && decibels.size() >= int(120 / DriftDetect::frameSeconds), decibels);
    };
    QObject::connect(process, &MediaProcess::readyReadStandardOutput, owner, [process, energy] {
        energy->feed(process->readAllStandardOutput());
    });
    QObject::connect(process, &MediaProcess::errorOccurred, owner, [finish](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) finish(false);
    });
    QObject::connect(process, &MediaProcess::finished, owner, [finish](int code, QProcess::ExitStatus status) {
        finish(code == 0 && status == QProcess::NormalExit);
    });
    QTimer::singleShot(300000, process, [process] { if (process->state() != QProcess::NotRunning) process->kill(); });
    process->start("ffmpeg", QStringList{"-nostdin", "-v", "error", "-threads", "1", "-protocol_whitelist", "file,pipe"} +
        timedAudio(args, origin(track, startTime), DriftDetect::sampleRate, 0, 0,
                   "highpass=f=300,lowpass=f=3400," + sumAndDifference(DriftDetect::sampleRate), 2) +
        QStringList{"pipe:1"});
    return true;
}
}
