#pragma once

#include "PlaybackStore.h"
#include "MediaProcess.h"
#include <QObject>
#include <QTemporaryDir>
#include <QTimer>
#include <functional>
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
    // Whether the audio is being read or fitted for a fix.
    bool checking() const { return listening; }
    Q_INVOKABLE void applyFix();
    Q_INVOKABLE void undoFix();
    Q_INVOKABLE void dismissFix();
    // How the copies look and where their first row goes. mpv anchors them by their top edge, so no row count is needed.
    struct Look {
        QString font;
        double size = 55, outline = 2, background = 0;
        // From the top, in 720ths of the height, like the font size.
        double margin = 34;
        bool operator==(const Look &other) const {
            return font == other.font && size == other.size && outline == other.outline && background == other.background
                && margin == other.margin;
        }
    };
    void setLook(const Look &value);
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
    QString audioIdentity() const;
    QVariantMap track() const;
    void save(const SubtitleTiming &value);
    // Every text track plays from a copy, which places itself by its top edge and makes up for the main track's speed.
    bool needsCopy() const { return !cues.isEmpty(); }
    // Puts the timing on its way, or the current one, on screen again, for a new speed or look.
    void restart();
    // Puts a timing on screen: a copy written off the window's thread, added and selected with requests that
    // don't wait for mpv, or the track itself. `done` learns whether mpv shows it.
    using Applied = std::function<void(bool shows)>;
    struct Job {
        // Every cancellation retires the token, so a late worker changes nothing.
        unsigned id;
        SubtitleTiming timing;
        Applied done;
        // The audio a fix was found for. It stops when that changes.
        QString audio;
        // Empty while it is written, and for the track itself.
        QString copy;
        enum Stage { Writing, Adding, Selecting } stage = Writing;
    };
    void start(const SubtitleTiming &value, Applied done = {}, const QString &forAudio = {});
    void cancelJob(bool tell);
    void advance();
    void collect();
    bool showing(const QString &copy) const;
    // Whether mpv took the request. It answers only those.
    bool select(int id, bool copy);
    void hideUndoLater();
    bool async(const QList<QByteArray> &arguments);

    Playback &player;
    SubtitleSync &sync;
    QString key, summary;
    // The track and audio a check found nothing to fix for, so it isn't read again.
    QString checked;
    // The audio the current check or offer was made for.
    QString audio, offeredFor;
    // The copy mpv shows, or empty for the track itself.
    QString shown;
    std::optional<Job> job;
    unsigned generation = 0;
    QTimer applyTimeout;
    Look look;
    // Settings change in bursts, such as while the picture in picture window is resized.
    QTimer lookSettling;
    int originalId = -1;
    SubtitleTiming current;
    std::optional<SubtitleTiming> suggested, before;
    enum { FixNone, FixOffered, FixApplied } fixState = FixNone;
    QByteArray source, ass;
    QList<SubtitleCue> cues;
    bool requested = false, listening = false;
    unsigned detection = 0, applied = 0;
    quint64 listener = 0;
    MediaProcess *extractor = nullptr;
    QTemporaryDir directory;
};
