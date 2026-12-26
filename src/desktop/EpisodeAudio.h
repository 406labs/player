#pragma once
#include <QList>
#include <QPair>
#include <QStringList>
#include <atomic>

namespace EpisodeAudio {
using Words = QList<quint32>;
using Span = QPair<double, double>;
struct Result {
    Span opening, ending;
    double offerStart = -1; // May precede the first fingerprint midpoint.
};
struct Track {
    int stream = -1, ordinal = 0, count = 1;
    QString language;
};
QString dismissalKey(const QString &path);
// start is the timestamp playback counts this file from, as mpv reports it.
Result analyze(const QString &path, Track track, double duration, const QStringList &files,
               const QString &cache, const std::atomic_uint &generation, unsigned request, int kinds = 3, double start = 0);
qint64 trim(const QString &cache, qint64 limit);
}
