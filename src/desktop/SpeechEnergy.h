#pragma once
#include "MediaProcess.h"
#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QVariantMap>
#include <functional>
#include <memory>

namespace DriftDetect { class Energy; }

// Reads an audio track through a speech band filter, keeping one power value per 25 ms, so that a
// feature-length film never sits in memory as samples. Both subtitle tracks check the same audio, so
// requests for a track already being read wait for that pass, and the last result is kept.
class SpeechEnergy final : public QObject {
    Q_OBJECT
public:
    using Done = std::function<void(bool ok, const QList<float> &decibels)>;
    static SpeechEnergy &shared();
    // Calls `done` later on the receiver's thread with the frames, or false when too little of the track
    // could be read. Returns 0, and never calls `done`, when the track has no file.
    quint64 listen(const QString &media, const QVariantMap &track, double startTime, QObject *receiver, Done done);
    void cancel(quint64 ticket);
    // Drops the last result, for a file that closes: one opened again at the same path may have other sound.
    void forget();
    // FFmpeg processes started, for the tests.
    int passes() const { return started; }
    explicit SpeechEnergy(QObject *parent = nullptr) : QObject(parent) {}
    ~SpeechEnergy() override;
private:
    struct Waiter { QPointer<QObject> receiver; Done done; };
    struct Pass {
        MediaProcess *process = nullptr;
        std::shared_ptr<DriftDetect::Energy> energy;
        QHash<quint64, Waiter> waiters;
    };
    void finish(const QString &key, bool ok);
    static void deliver(const Waiter &waiter, bool ok, const QList<float> &decibels);
    QHash<QString, Pass> running;
    QString lastKey;
    QList<float> last;
    quint64 tickets = 0;
    int started = 0;
};
