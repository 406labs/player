#pragma once
#include "SubtitleCreation.h"
#include "VideoTracks.h"

// Creates subtitles for several videos, one after the other, without opening them. It has its
// own set of jobs, so the open video keeps its choices and results.
class SubtitleQueue final : public QObject {
    Q_OBJECT
public:
    enum class State { Waiting, Working, Ready, Skipped, Failed, Stopped };
    struct Choice {
        // The language to create. Empty for the one Player suggests.
        QString target;
        // "audio", or the language of the subtitles to translate. Empty to decide for each video,
        // which also skips the ones that have subtitles in the target language.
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
    };
    // Saves a result with its video.
    using Keep = std::function<bool(const QString &video, const GeneratedSubtitle &)>;
    // The free bytes in a folder, or -1.
    using Space = std::function<qint64(const QString &folder)>;
    struct Setup {
        Keep keep;
        Space space;
        QString whisper, translator, transcriptions, translations;
        LocalTranslation::Detector detector;
    };
    SubtitleQueue(TranscriptionModels &speech, TranscriptionModels &translators, SubtitleTurn &turn, Setup setup = {});
    ~SubtitleQueue() override;

    // Approved lists the model files the user agreed to download. A video that's already here
    // starts over with the new choice, except while it's being worked on.
    void add(const QStringList &videos, const Choice &choice, const QStringList &approved = {});
    // Tries a video again, with its language if that's what was missing.
    void retry(const QString &video, const QString &language = {});
    // Stops one video. The rest continue.
    void cancel(const QString &video);
    // Stops this video and the ones that follow.
    void stop();
    // Continues after something that would have stopped every video.
    void resume(const QStringList &approved = {});

    const QList<Item> &items() const { return videos; }
    bool active() const;
    // Why the queue is waiting for the user, if it is.
    QString paused() const { return obstacle; }
    // The current video's job, for its progress.
    const SubtitleCreation &work() const { return creation; }
signals:
    void changed();
private:
    TranscriptionModels &speech, &translators;
    SubtitleTurn &turn;
    const Setup setup;
    PlaybackRecord record;
    LocalTranscription transcription;
    LocalTranslation translation;
    SubtitleCreation creation;
    QList<Item> videos;
    QStringList approved;
    QString obstacle;
    VideoTracks tracks;
    MediaProcess *probe = nullptr;
    qsizetype current = -1;
    // The current video's job has started, and has reported a result.
    bool running = false, made = false;
    // The subtitles saved last for the current video.
    QString kept;
    qsizetype find(const QString &video) const;
    static bool store(const QString &video, const GeneratedSubtitle &track);
    bool attach(const GeneratedSubtitle &track);
    void show();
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
