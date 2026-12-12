#pragma once
#include <QList>
#include <QPair>
#include <QStringList>
#include <atomic>

namespace EpisodeAudio {
using Words = QList<quint32>;
using Span = QPair<double, double>;
struct Result { Span opening, ending; };
Words fingerprint(const QByteArray &pcm);
Span match(const Words &current, const Words &reference, bool ending);
Result analyze(const QString &path, int ordinal, double duration, QStringList files,
               const QString &cache, const std::atomic_uint &generation, unsigned request);
qint64 trim(const QString &cache, qint64 limit);
}
