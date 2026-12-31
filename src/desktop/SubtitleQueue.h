#pragma once
#include "SubtitleWork.h"

// Creates subtitles for several videos, one after the other, without opening them. It has its
// own set of jobs, so the open video keeps its choices and results.
class SubtitleQueue final : public QObject {
    Q_OBJECT
    // The videos and how each one is doing, for the list. The other properties follow the progress.
    Q_PROPERTY(QVariantList videos READ rows NOTIFY listed)
    Q_PROPERTY(bool active READ active NOTIFY changed)
    Q_PROPERTY(QString paused READ paused NOTIFY changed)
    Q_PROPERTY(QVariantMap missing READ missing NOTIFY changed)
    Q_PROPERTY(QString summary READ summary NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY changed)
    Q_PROPERTY(QString timeLeft READ timeLeft NOTIFY changed)
    Q_PROPERTY(QString outcome READ outcome NOTIFY changed)
    Q_PROPERTY(bool failed READ failed NOTIFY changed)
    Q_PROPERTY(bool unsaved READ unsaved NOTIFY changed)
    Q_PROPERTY(QVariantList languages READ languages CONSTANT)
public:
    enum class State { Waiting, Working, Ready, Skipped, Failed, Stopped };
    struct Choice {
        // The language to create. Empty for the one Player suggests.
        QString target;
        // "audio", the language of the subtitles to translate, or the key of one track. Empty to decide
        // for each video, which also skips the ones that have subtitles in the target language.
        QString source;
        // The language of the source, when someone corrected it, and the transcription model.
        QString language, model;
    };
    struct Item {
        QString file;
        Choice choice;
        State state = State::Waiting;
        // Why it was skipped or failed, or what to know about the result.
        QString note = {};
        bool needsLanguage = false;
        // The subtitles in the wanted language, once they're ready.
        GeneratedSubtitle result = {};
        // Someone asked for it in the video itself, so the job goes back there when that opens again.
        bool opened = false;
        // Whether it's switched on there.
        bool switches = true;
        // What to create after what's being created now.
        std::optional<Choice> then = {};
    };
    // What happens to a video with its choice: Waiting if subtitles can be made, or why they won't be.
    struct Plan {
        State state = State::Waiting;
        QString note = {};
    };
    // Whether the choice is clear without reading what unlabeled subtitles say, which takes a while.
    static bool settled(const SubtitleCreation &creation, const Choice &choice);
    // Sets the job up for the video it shows.
    static Plan plan(SubtitleCreation &creation, const LocalTranscription &transcription, const Choice &choice);
    // Saves a result with its video. Saved is the record of the video, for one that isn't open.
    using Keep = std::function<bool(const QString &video, const GeneratedSubtitle &, const PlaybackRecord &saved)>;
    // The free bytes in a folder, or -1.
    using Space = std::function<qint64(const QString &folder)>;
    struct Setup {
        Keep keep;
        Space space;
        SubtitleWork::Programs programs;
    };
    SubtitleQueue(TranscriptionModels &speech, TranscriptionModels &translators, SubtitleTurn &turn, Setup setup = {});
    ~SubtitleQueue() override;

    // Approved lists the model files the user agreed to download. A video that's already here
    // starts over with the new choice, except while it's being worked on.
    void add(const QStringList &videos, const Choice &choice, const QStringList &approved = {});
    // The job of the open video goes on here when someone leaves that video, from where it is. Then the open video's
    // set has nothing left to do, or only waits.
    void takeOver(std::unique_ptr<SubtitleWork> &open, const QString &video, const VideoTracks &tracks);
    // Gives such a job back to its video, which is open again.
    void giveBack(std::unique_ptr<SubtitleWork> &open, const QString &video, const VideoTracks &tracks);
    // Tries a video again, with its language if that's what was missing.
    Q_INVOKABLE void retry(const QString &video, const QString &language = {});
    // Stops one video. The rest continue.
    Q_INVOKABLE void cancel(const QString &video);
    // Stops this video and the ones that follow.
    Q_INVOKABLE void stop();
    // Continues after something that would have stopped every video.
    Q_INVOKABLE void resume(const QStringList &approved = {});
    // Forgets the videos once they're all done. Their subtitles stay.
    Q_INVOKABLE void clear();
    // Puts a copy of the new subtitles next to each video.
    Q_INVOKABLE void saveBeside();
    // Saves a result with a video that isn't open.
    static bool store(const QString &video, const GeneratedSubtitle &track, const PlaybackRecord &saved);

    const QList<Item> &items() const { return videos; }
    QVariantList rows() const;
    bool active() const;
    // Why the queue is waiting for the user, if it is, and the model files it would need to continue.
    QString paused() const { return obstacle; }
    QVariantMap missing() const { return lacking; }
    // How far the queue is, or how it ended: "3 of 5 · 42%", or "4 ready · 1 didn’t work".
    QString summary() const;
    QString status() const { return set->creation.status(); }
    // The current video's.
    double progress() const { return set->creation.overall(); }
    // For all the videos that are left.
    QString timeLeft() const;
    // The seconds left, from the current video's time and progress so far, the usual time for one
    // and how many are waiting. Negative while it's too early to tell.
    static double remaining(double elapsed, double done, double usual, int waiting);
    // How it ended, in a sentence: "4 videos now have English subtitles. 1 didn’t work."
    QString outcome() const;
    bool failed() const;
    bool unsaved() const;
    // What someone can answer when Player can't tell a language.
    QVariantList languages() const;
    // The current video's job, for its progress.
    const SubtitleCreation &work() const { return set->creation; }
signals:
    void changed();
    // A video was added or removed, or its state changed.
    void listed();
private:
    TranscriptionModels &speech, &translators;
    SubtitleTurn &turn;
    const Setup setup;
    PlaybackRecord record;
    std::unique_ptr<SubtitleWork> set;
    QList<Item> videos;
    QStringList approved;
    QString obstacle;
    QVariantMap lacking;
    VideoTracks tracks;
    MediaProcess *probe = nullptr;
    // About the current video, and the copies to save beside each.
    DriveQuestion asking;
    DriveQuestions copying;
    qsizetype current = -1;
    // The current video's job has started, and has reported a result.
    bool running = false, made = false;
    // The subtitles saved last for the current video.
    QString kept;
    // How long the ready ones took, without downloads.
    double spent = 0;
    int timed = 0;
    qsizetype find(const QString &video) const;
    int count(State state) const;
    void update();
    void attach(const GeneratedSubtitle &track, const GeneratedSubtitle::Attached &done);
    void show();
    // Listens to the set, which can be a new one.
    void follow();
    void next();
    void begin(const VideoTracks &found);
    // Chooses what to make the subtitles from, once the languages are known.
    void decide();
    void settle();
    // Whether the disk is too full for the current video's audio.
    bool cramped() const;
    void finish(State state, const QString &note = {});
    // Puts the current video back. The next ones would fail for the same reason.
    void pause(const QString &reason);
    void release();
};
