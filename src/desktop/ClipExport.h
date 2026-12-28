#pragma once

#include "ClipFormat.h"
#include "ClipWatch.h"
#include "JobFolder.h"
#include "MediaProcess.h"
#include "PlaybackStore.h"
#include <QElapsedTimer>
#include <QTimer>
#include <memory>

class Playback;

class ClipExport final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool editing READ isEditing NOTIFY changed)
    Q_PROPERTY(bool previewing READ previewing NOTIFY changed)
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(bool canExport READ canExport NOTIFY availabilityChanged)
    Q_PROPERTY(bool canUseBookmarks READ canUseBookmarks NOTIFY availabilityChanged)
    // The outputs this file offers, as {mode, title}, for exports that skip the editor.
    Q_PROPERTY(QVariantList formats READ formats NOTIFY availabilityChanged)
    Q_PROPERTY(QStringList modes MEMBER modes NOTIFY prepared)
    Q_PROPERTY(QStringList subtitles MEMBER subtitles NOTIFY prepared)
    Q_PROPERTY(QString audioTitle MEMBER audioTitle NOTIFY prepared)
    Q_PROPERTY(QString name READ name NOTIFY prepared)
    Q_PROPERTY(int selectedSubtitle MEMBER selectedSubtitle NOTIFY prepared)
    Q_PROPERTY(bool hasVideo READ hasVideo NOTIFY prepared)
    Q_PROPERTY(double duration READ duration NOTIFY prepared)
    Q_PROPERTY(double start READ start NOTIFY rangeChanged)
    Q_PROPERTY(double end READ end NOTIFY rangeChanged)
    Q_PROPERTY(double step MEMBER step NOTIFY prepared)
    Q_PROPERTY(QString error MEMBER error NOTIFY changed)
    Q_PROPERTY(QString output MEMBER output NOTIFY changed)
    Q_PROPERTY(double progress MEMBER progress NOTIFY progressChanged)
public:
    explicit ClipExport(Playback &player);
    ~ClipExport() override;
    bool running() const { return bool(staging); }
    bool isEditing() const { return editing; }
    bool previewing() const { return previewTimer.isActive(); }
    bool canExport() const;
    bool canUseBookmarks() const;
    bool hasVideo() const { return job.videoStream >= 0; }
    double start() const { return job.range.start; }
    double end() const { return job.range.end; }
    double duration() const { return job.range.duration; }
    QString name() const { return job.name; }
    Q_INVOKABLE QString timestamp(double time) const { return ClipRange::timestamp(time); }
    Q_INVOKABLE QString thumbnail(double time) const;
    Q_INVOKABLE void toggle();
    Q_INVOKABLE void beginTracking();
    Q_INVOKABLE void markStart();
    Q_INVOKABLE void markEnd();
    // Exports without the editor. range is "line", "bookmarks" or "last" followed by seconds.
    Q_INVOKABLE void quickExport(const QString &range, int mode, const QString &folder);
    Q_INVOKABLE void adjust(bool trailing, double time);
    Q_INVOKABLE void moveTo(double time);
    Q_INVOKABLE void scrub(double time);
    Q_INVOKABLE void preview();
    // Editor presets: the subtitle line at the playhead, the seconds that end there, or the bookmarks around it.
    Q_INVOKABLE void selectLine();
    Q_INVOKABLE void selectLast(double seconds);
    Q_INVOKABLE void selectBookmarks();
    Q_INVOKABLE void chooseFolder(QString name, int mode, int subtitle);
    Q_INVOKABLE void reveal() const;
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void dismiss();
    void exportTo(const QString &directory, QString name, int mode, int subtitle);
signals:
    void changed();
    void availabilityChanged();
    void rangeChanged();
    void prepared();
    void progressChanged();
    void subtitleSuggested(int subtitle);
private:
    Playback &player;
    ClipFormat job;
    QStringList modes, subtitles;
    QVariantList textTracks;
    int selectedSubtitle = 0;
    QString audioTitle, error, output;
    double markedStart = -1, markedEnd = -1, step = 1./30., progress = 0;
    bool editing = false, armed = false, cancelling = false, quick = false, stuck = false;
    // Two short checks can come before the export itself.
    enum { CheckEncoder, CheckKeyframe, Export } phase = Export;
    // The runs after the current one. Sound takes about a tenth of the time when a picture follows.
    QList<QStringList> runs;
    static constexpr double soundShare = .1;
    double finished = 0;
    QTimer previewTimer;
    QElapsedTimer elapsed;
    SubtitleTiming timing;
    std::unique_ptr<JobFolder> staging;
    MediaProcess process;
    ClipWatch watch{process};
    // The encoder check only prints text. FFmpeg may have hung there once, and the export can do without it.
    QTimer checkLimit;
    QByteArray log;
    bool editable() const;
    ClipRange surrounding() const;
    QVariantList formats() const;
    static QString title(ClipFormat::Mode mode);
    // Lines mpv has shown, in the track's own times, so a line stays in reach after it ends.
    struct Seen { qint64 track; double first, last; };
    QList<Seen> seen;
    void remember();
    // The line on screen, else the last shown line that ended within a minute, else the next one
    // within a minute, after the track's timing corrections. Invalid when there is none.
    ClipRange line() const;
    ClipRange last(double seconds) const;
    void prepare();
    void pause(bool paused);
    void stopPreview();
    void select(double from, double to);
    void updatePreview();
    bool configure(QString name, int mode, int subtitle);
    bool apply(QString name, int mode, int subtitle);
    void launch(const QString &directory);
    // Goes on to the next step, with what the last one printed.
    void next(bool success);
    void finish(bool success);
};
