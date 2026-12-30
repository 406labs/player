#pragma once

#include "MediaProcess.h"
#include <QHash>
#include <QObject>
#include <QTimer>

// Notices when FFmpeg is stuck. A slow export still reads its files or moves on, even from a slow
// drive, so only one that does neither for the whole limit counts.
class ClipWatch final : public QObject {
    Q_OBJECT
public:
    // Counts checks instead of time, so a computer that slept doesn't end an export.
    explicit ClipWatch(int interval = 5000, int limit = 60);
    // The process has to stay until stop().
    void start(const MediaProcess &process);
    void stop() { timer.stop(); }
    // FFmpeg repeats its progress even when nothing changes.
    void progress(const QByteArray &line);
signals:
    void stuck();
private:
    void check();
    const MediaProcess *process = nullptr;
    const int limit;
    int idle = 0;
    bool moved = false;
    quint64 position = 0;
    QHash<QByteArray, QByteArray> values;
    QTimer timer;
};
