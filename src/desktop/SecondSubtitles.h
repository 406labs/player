#pragma once

#include "PlaybackStore.h"
#include "MediaProcess.h"
#include <QObject>
#include <QTemporaryDir>
#include <optional>

class Playback;
class SubtitleSync;

// The subtitle track shown at the top as well. It gets its own timing fixes, found and offered like the main
// track's and under the same two settings, and saved for that track alone, so neither track moves the other.
class SecondSubtitles final : public QObject {
    Q_OBJECT
    // 0 no offer, 1 offered, 2 just applied, as for the main track.
    Q_PROPERTY(int fixState READ fixStateValue NOTIFY fixChanged)
    Q_PROPERTY(QString fixSummary READ fixSummary NOTIFY fixChanged)
public:
    SecondSubtitles(Playback &player, SubtitleSync &sync);
    ~SecondSubtitles() override;
    int fixStateValue() const { return fixState; }
    QString fixSummary() const { return summary; }
    const SubtitleTiming &timing() const { return current; }
    bool hasCues() const { return !cues.isEmpty(); }
    Q_INVOKABLE void applyFix();
    Q_INVOKABLE void undoFix();
    Q_INVOKABLE void dismissFix();
signals:
    void fixChanged();
private:
    void refresh();
    void clear();
    void decode();
    bool wantsSuggestion() const;
    void suggest();
    void cancelDetection();
    void fit(const QList<float> &decibels, unsigned request);
    void offer(const SubtitleTiming &next);
    void clearFix();
    QString dismissalKey() const;
    QVariantMap track() const;
    bool commit(const SubtitleTiming &value);
    // mpv plays the second subtitle at the main track's speed too, so a copy makes up for it.
    bool needsCopy(const SubtitleTiming &value) const;
    double mainSpeed() const;
    void speedChanged();
    bool render(const SubtitleTiming &value);
    void removeRendered(bool restore);

    Playback &player;
    SubtitleSync &sync;
    QString key, summary, renderedPath;
    // The track and audio a check found nothing to fix for, so it isn't read again.
    QString checked;
    int originalId = -1;
    SubtitleTiming current;
    std::optional<SubtitleTiming> suggested, before;
    enum { FixNone, FixOffered, FixApplied } fixState = FixNone;
    QByteArray source, ass;
    QList<SubtitleCue> cues;
    bool requested = false, listening = false, committing = false;
    unsigned detection = 0;
    MediaProcess *extractor = nullptr, *listener = nullptr;
    QTemporaryDir directory;
};
