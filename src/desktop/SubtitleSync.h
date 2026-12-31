#pragma once

#include "LineMatch.h"
#include "AudioWaveform.h"
#include "DriveQuestion.h"
#include "DriftDetect.h"
#include "PlaybackStore.h"
#include "MediaProcess.h"
#include <QObject>
#include <QTemporaryDir>
#include <functional>
#include <optional>

class Playback;

class SubtitleSync final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList rows READ rows NOTIFY rowsChanged)
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY rowsChanged)
    Q_PROPERTY(QString status READ status NOTIFY rowsChanged)
    Q_PROPERTY(QString track READ track NOTIFY rowsChanged)
    Q_PROPERTY(bool hasTrack READ hasTrack NOTIFY rowsChanged)
    Q_PROPERTY(bool hasCues READ hasCues NOTIFY rowsChanged)
    Q_PROPERTY(bool adjusted READ adjusted NOTIFY rowsChanged)
    Q_PROPERTY(bool styled READ styled NOTIFY rowsChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY historyChanged)
    Q_PROPERTY(bool anchored READ anchored NOTIFY rowsChanged)
    Q_PROPERTY(int firstLine READ firstLine NOTIFY rowsChanged)
    Q_PROPERTY(double rate READ rate NOTIFY rowsChanged)
    Q_PROPERTY(int selected READ selected NOTIFY selectionChanged)
    Q_PROPERTY(int current READ current NOTIFY currentChanged)
    Q_PROPERTY(double currentStart READ currentStart NOTIFY currentChanged)
    Q_PROPERTY(int pinned READ pinned NOTIFY pinChanged)
    Q_PROPERTY(double pinTime READ pinTime NOTIFY pinChanged)
    Q_PROPERTY(QString pinText READ pinText NOTIFY pinChanged)
    Q_PROPERTY(bool detecting READ detecting NOTIFY detectingChanged)
    // Offers a timing fix found in the background, like Skip Intro: 0 none, 1 offered, 2 just applied.
    Q_PROPERTY(int fixState READ fixStateValue NOTIFY fixChanged)
    Q_PROPERTY(QString fixSummary READ fixSummary NOTIFY fixChanged)
    Q_PROPERTY(bool suggestFixes READ suggestsFixes WRITE setSuggestFixes NOTIFY optionsChanged)
    Q_PROPERTY(bool autoFix READ autoFixes WRITE setAutoFix NOTIFY optionsChanged)
public:
    SubtitleSync(Playback &player, const AudioWaveform &wave);
    ~SubtitleSync() override;
    QVariantList rows() const { return visibleRows; }
    QString query() const { return search; }
    QString status() const { return message; }
    QString track() const { return label; }
    bool hasTrack() const { return !key.isEmpty(); }
    bool hasCues() const { return !cues.isEmpty(); }
    bool adjusted() const { return timing.offset != 0 || timing.rate != 1 || !timing.shifts.empty(); }
    bool styled() const { return !ass.isEmpty(); }
    bool canUndo() const { return !history.isEmpty(); }
    bool anchored() const { return anchor.has_value(); }
    int firstLine() const { return anchor ? anchor->line : -1; }
    double rate() const { return timing.rate; }
    int selected() const { return selection; }
    int current() const { return activeCue; }
    double currentStart() const { return latestStart; }
    int pinned() const { return pin ? pin->line : -1; }
    double pinTime() const { return pin ? pin->videoTime : -1; }
    QString pinText() const;
    bool detecting() const { return detectingDrift; }
    int fixStateValue() const { return fixState; }
    QString fixSummary() const { return fixSummaryText; }
    bool suggestsFixes() const { return suggestFixes; }
    bool autoFixes() const { return autoFix; }
    void setSuggestFixes(bool value);
    void setAutoFix(bool value);
    void setQuery(const QString &value);
    Q_INVOKABLE void setActive(bool active);
    Q_INVOKABLE void select(int id);
    Q_INVOKABLE QVariantList findLines(const QString &text) const;
    Q_INVOKABLE void shift(double delta, bool following);
    Q_INVOKABLE void shiftBoth(double delta);
    Q_INVOKABLE void match(bool second);
    Q_INVOKABLE void reset();
    Q_INVOKABLE void undo();
    Q_INVOKABLE void exportFile(bool preserveStyle);
    // Tells whether it was saved.
    void exportTo(const QString &path, bool preserveStyle, const std::function<void(bool)> &done);
    Q_INVOKABLE QVariantList range(double start, double span) const;
    Q_INVOKABLE double snap(double delta, double tolerance, bool snapToAudio) const;
    // Drift correction keeps the pinned line in place and moves another line to a video time.
    Q_INVOKABLE void setPin(int id);
    Q_INVOKABLE QVariantMap stretched(int id, double videoTime) const;
    Q_INVOKABLE bool stretch(int id, double videoTime);
    Q_INVOKABLE bool stretchBy(int id, double delta);
    // Reads the whole audio track and fits speed and offset, through the pin if there is one.
    Q_INVOKABLE void detectDrift();
    Q_INVOKABLE void cancelDetection();
    Q_INVOKABLE void applyFix();
    Q_INVOKABLE void undoFix();
    Q_INVOKABLE void dismissFix();
signals:
    void rowsChanged();
    void historyChanged();
    void selectionChanged();
    void currentChanged();
    void sourceChanged();
    void pinChanged();
    void detectingChanged();
    void fixChanged();
    void optionsChanged();
private:
    void refresh();
    void clear();
    void rebuild();
    void positionChanged();
    void decode();
    struct Shift {
        std::optional<SubtitleTiming> subtitles;
        std::optional<double> audio;
    };
    void forgetShifts(bool audio);
    bool commit(const SubtitleTiming &value, bool undoing = false, std::optional<double> audio = {});
    void applyAudio(double delay);
    bool render(const SubtitleTiming &value);
    void removeRendered(bool restore);
    QByteArray contents(const SubtitleTiming &value, bool styles) const;

    Playback &player;
    QString key, label, message, search;
    bool active = false, committing = false, requested = false;
    int selection = -1, activeCue = -1, originalId = -1;
    QString renderedPath;
    double latestStart = -1;
    // The shared timeline undoes edits in order, regardless of the focused lane.
    QList<Shift> history;
    QString audioKey;
    struct MatchPoint { int line; double videoTime; };
    std::optional<MatchPoint> anchor, pin;
    std::optional<SubtitleTiming> stretchedTiming(int id, double videoTime) const;
    bool listen();
    void fitDrift(const QList<float> &decibels, unsigned request);
    std::optional<SubtitleTiming> proposal(const DriftDetect::Result &result, bool pinned, QString &summary) const;
    void setDetecting(bool value);
    QString dismissalKey() const;
    bool wantsSuggestion() const;
    void suggest();
    void offerFix(const SubtitleTiming &next, const QString &summary);
    void clearFix();
    MediaProcess *listener = nullptr;
    unsigned detection = 0;
    // listening: any detection is running. interactive: the drawer asked and shows it.
    bool detectingDrift = false, listening = false, interactive = false, fixing = false;
    enum { FixNone, FixOffered, FixApplied } fixState = FixNone;
    std::optional<SubtitleTiming> suggested;
    QString suggestedMessage, fixSummaryText;
    bool suggestFixes = true, autoFix = false;
    SubtitleTiming timing;
    QTemporaryDir directory;
    DriveQuestions exporting;
    QByteArray source, ass;
    QList<SubtitleCue> cues;
    QList<LineMatch::Line> searchText;
    QVariantList visibleRows;
    QMultiMap<double,int> starts;
    MediaProcess *extractor = nullptr;
    const AudioWaveform &wave;
};
