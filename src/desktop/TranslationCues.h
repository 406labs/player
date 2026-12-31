#pragma once
#include "PlaybackStore.h"
#include <QJsonArray>

// Only cue text crosses the inference boundary. Timings and the original
// selection are owned by Player, including when a translation needs a retry.
class TranslationCues {
public:
    bool read(const QByteArray &source);
    // What each cue says, to find out which language it's in.
    QStringList lines() const;
    const QList<SubtitleCue> &times() const { return cues; }
    // These cues stay as they are, and aren't sent to be translated.
    void keep(const QList<bool> &cues) { kept = cues; }
    QByteArray request() const;
    QByteArray render(const QByteArray &reply, const QString &target, const SubtitleTiming &timing) const;
private:
    QList<SubtitleCue> cues;
    QJsonArray rows;
    QList<bool> kept;
};
