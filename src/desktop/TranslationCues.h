#pragma once
#include "PlaybackStore.h"
#include <QJsonArray>

// Only cue text crosses the inference boundary. Timings and the original
// selection are owned by Player, including when a translation needs a retry.
class TranslationCues {
public:
    bool read(const QByteArray &source);
    QByteArray request() const;
    QByteArray render(const QByteArray &reply, const QString &target, const SubtitleTiming &timing) const;
private:
    QList<SubtitleCue> cues;
    QJsonArray rows;
};
