#pragma once

#include "PlaybackStore.h"
#include <QObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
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
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY rowsChanged)
    Q_PROPERTY(bool anchored READ anchored NOTIFY rowsChanged)
    Q_PROPERTY(int firstLine READ firstLine NOTIFY rowsChanged)
    Q_PROPERTY(double rate READ rate NOTIFY rowsChanged)
    Q_PROPERTY(int selected READ selected NOTIFY selectionChanged)
    Q_PROPERTY(int current READ current NOTIFY currentChanged)
    Q_PROPERTY(double currentStart READ currentStart NOTIFY currentChanged)
    Q_PROPERTY(QString waveformStatus READ waveformStatus NOTIFY waveformChanged)
public:
    explicit SubtitleSync(Playback &player);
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
    QString waveformStatus() const { return waveMessage; }
    void setQuery(const QString &value);
    Q_INVOKABLE void setActive(bool active);
    Q_INVOKABLE void select(int id);
    Q_INVOKABLE QVariantList findLines(const QString &text) const;
    Q_INVOKABLE void shift(double delta, bool following);
    Q_INVOKABLE void match(bool second);
    Q_INVOKABLE void reset();
    Q_INVOKABLE void undo();
    Q_INVOKABLE void exportFile(bool preserveStyle);
    bool exportTo(const QString &path, bool preserveStyle) const;
    Q_INVOKABLE void waveform(double start, double span);
    Q_INVOKABLE void stopWaveform();
    Q_INVOKABLE QVariantList peaks(double start, double span, int bins) const;
    Q_INVOKABLE QVariantList range(double start, double span) const;
    Q_INVOKABLE double snap(double delta, double tolerance) const;
signals:
    void rowsChanged();
    void selectionChanged();
    void currentChanged();
    void waveformChanged();
    void sourceChanged();
private:
    void refresh();
    void clear();
    void rebuild();
    void positionChanged();
    void decode();
    void decodeWave();
    bool commit(const SubtitleTiming &value, bool undoing = false);
    bool render(const SubtitleTiming &value);
    void removeRendered(bool restore);
    QByteArray contents(const SubtitleTiming &value, bool styles) const;

    Playback &player;
    QString key, label, message, search;
    bool active = false, committing = false, requested = false;
    int selection = -1, activeCue = -1, originalId = -1;
    QString renderedPath;
    double latestStart = -1;
    QList<SubtitleTiming> history;
    struct MatchPoint { int line; double videoTime; };
    std::optional<MatchPoint> anchor;
    SubtitleTiming timing;
    QTemporaryDir directory;
    QByteArray source, ass;
    QList<SubtitleCue> cues;
    QStringList searchText;
    QVariantList visibleRows;
    QMultiMap<double,int> starts;
    QProcess *extractor = nullptr, *audio = nullptr;
    QTimer debounce;
    QString audioKey, waveMessage;
    struct WaveRange {
        double sourceStart, length;
        bool covers(double start, double end) const {
            return (sourceStart == 0 || start >= sourceStart) && end <= sourceStart + length;
        }
    };
    struct WaveBuffer {
        WaveRange range;
        QList<double> bins, onsets;
    };
    QList<WaveBuffer> waveCache;
    std::optional<WaveRange> pendingWave;
    double delay = 0;
    double desiredStart = 0, desiredSpan = 0;
    void cancelWaveRequest();
};
