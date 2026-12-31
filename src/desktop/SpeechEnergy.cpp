#include "SpeechEnergy.h"
#include "DriftDetect.h"
#include "MediaExtraction.h"
#include <QCoreApplication>
#include <QTimer>

SpeechEnergy &SpeechEnergy::shared() {
    static QPointer<SpeechEnergy> instance;
    if (!instance) instance = new SpeechEnergy(QCoreApplication::instance());
    return *instance;
}

SpeechEnergy::~SpeechEnergy() {
    // It goes with the application, which has no instance left to hand the programs to. They are its children then,
    // and are killed as they go.
    if (QCoreApplication::instance())
        for (auto &pass : running) MediaExtraction::stop(pass.process);
}

void SpeechEnergy::deliver(const Waiter &waiter, bool ok, const QList<float> &decibels) {
    if (!waiter.receiver) return;
    // Always later, so a caller can record that it is listening before the answer arrives.
    QTimer::singleShot(0, waiter.receiver, [done = waiter.done, ok, decibels] { done(ok, decibels); });
}

quint64 SpeechEnergy::listen(const QString &media, const QVariantMap &track, double startTime, QObject *receiver, Done done) {
    using namespace MediaExtraction;
    const auto args = input(media, track, true);
    if (args.isEmpty()) return 0;
    const auto at = origin(track, startTime);
    // The file isn't looked at here, as its drive may not answer. forget() drops the result once it closes.
    const QString key = args.join('\n') + '\n' + (at ? QString::number(*at, 'f', 6) : QStringLiteral("-"));
    const quint64 ticket = ++tickets;
    const Waiter waiter{receiver, std::move(done)};
    if (key == lastKey) {
        deliver(waiter, true, last);
        return ticket;
    }
    if (auto it = running.find(key); it != running.end()) {
        it->waiters.insert(ticket, waiter);
        return ticket;
    }
    auto &pass = running[key];
    pass.waiters.insert(ticket, waiter);
    pass.energy = std::make_shared<DriftDetect::Energy>();
    auto *process = pass.process = new MediaProcess(this);
    process->setStandardErrorFile(MediaProcess::nullDevice());
    connect(process, &MediaProcess::readyReadStandardOutput, this, [process, energy = pass.energy] {
        energy->feed(process->readAllStandardOutput());
    });
    connect(process, &MediaProcess::errorOccurred, this, [this, key](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) finish(key, false);
    });
    connect(process, &MediaProcess::finished, this, [this, key](int code, QProcess::ExitStatus status) {
        finish(key, code == 0 && status == QProcess::NormalExit);
    });
    auto *limit = new QTimer(process);
    limit->setSingleShot(true);
    connect(limit, &QTimer::timeout, this, [this, key] { finish(key, false); });
    limit->start(300000);
    ++started;
    start(process, "ffmpeg", QStringList{"-nostdin", "-v", "error", "-threads", "1", "-protocol_whitelist", "file,pipe"} +
        timedAudio(args, at, DriftDetect::sampleRate, 0, 0,
                   "highpass=f=300,lowpass=f=3400," + sumAndDifference(DriftDetect::sampleRate), 2) +
        QStringList{"pipe:1"});
    return ticket;
}

void SpeechEnergy::finish(const QString &key, bool ok) {
    const auto it = running.find(key);
    if (it == running.end()) return;
    auto pass = std::move(*it);
    running.erase(it);
    pass.energy->feed(pass.process->readAllStandardOutput());
    MediaExtraction::stop(pass.process);
    const auto decibels = pass.energy->decibels();
    ok = ok && decibels.size() >= int(120 / DriftDetect::frameSeconds);
    if (ok) {
        lastKey = key;
        last = decibels;
    }
    for (const auto &waiter : std::as_const(pass.waiters)) deliver(waiter, ok, decibels);
}

void SpeechEnergy::forget() {
    lastKey.clear();
    last.clear();
}

void SpeechEnergy::cancel(quint64 ticket) {
    for (auto it = running.begin(); it != running.end(); ++it) {
        if (!it->waiters.remove(ticket)) continue;
        // Nobody else waits for this pass.
        if (it->waiters.isEmpty()) {
            MediaExtraction::stop(it->process);
            running.erase(it);
        }
        return;
    }
}
