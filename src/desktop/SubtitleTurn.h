#pragma once
#include <QObject>

// Only one video's subtitles are made at a time, as every job needs most of the computer's
// memory. The open video goes before the queue, because someone is waiting for it.
class SubtitleTurn final : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    // Whether the job can start now. If not, freed() says when to ask again.
    bool take(const QObject *job, bool open = false) {
        if (holder == job) return true;
        if (open) next = job;
        if (holder || (next && next != job)) return false;
        holder = job;
        next = nullptr;
        return true;
    }
    // For a job that ended or no longer wants to start.
    void leave(const QObject *job) {
        if (holder != job && next != job) return;
        if (holder == job) holder = nullptr;
        if (next == job) next = nullptr;
        emit freed();
    }
    // The job goes on, and this one has it from now on.
    void pass(const QObject *from, const QObject *to) { if (holder == from) holder = to; }
signals:
    void freed();
private:
    const QObject *holder = nullptr, *next = nullptr;
};
