#pragma once
#include "DriveQuestion.h"
#include "MediaProcess.h"
#include "TranscriptionModels.h"
#include "PlaybackStore.h"
#include <QTemporaryDir>
#include <functional>
#include <memory>

class LocalTranscription final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(QString track READ track NOTIFY changed)
    Q_PROPERTY(QString unavailable READ unavailable NOTIFY changed)
    Q_PROPERTY(QVariantList languages READ languages CONSTANT)
    Q_PROPERTY(QString resultPath READ resultPath NOTIFY changed)
    Q_PROPERTY(bool saved READ saved NOTIFY changed)
    Q_PROPERTY(QString resultTitle READ resultTitle NOTIFY changed)
    Q_PROPERTY(QString resultLanguage READ resultLanguage NOTIFY changed)
    Q_PROPERTY(bool resultMixed READ resultMixed NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY changed)
public:
    using Attach = GeneratedSubtitle::Attach;
    LocalTranscription(TranscriptionModels &models, const PlaybackRecord &record, Attach attach,
                       QString helper = {}, QString cache = {});
    ~LocalTranscription() override;
    // The job goes on for another owner, who gets its subtitles from now on.
    void serve(const PlaybackRecord &record, Attach attach);
    void setSource(const QString &video, bool hasVideo, double duration, const QVariantList &tracks,
                   double start = 0);
    void clear();
    bool available() const { return unavailable().isEmpty(); }
    QString unavailable() const;
    // Whether the temporary audio of a video this long fits in the free space.
    static bool fits(double seconds, qint64 free);
    QString track() const { return audio.value("label").toString(); }
    QVariantList languages() const;
    Q_INVOKABLE QString languageIssue(const QString &model, const QString &language) const;
    bool busy() const { return bool(job); }
    QString status() const;
    QString error() const { return failure; }
    double progress() const;
    // The parts in other languages come after everything else was heard once, which is this far.
    static constexpr double onceHeard = .8;
    bool hearsOthers() const { return others; }
    // The models have to be on disk already. "auto" listens to find the language. Someone who is certain
    // of the language gets it for the whole video. Otherwise other languages in it are found too.
    void start(const QString &model, bool enhanced, const QString &language, bool select = true, bool certain = true);
    Q_INVOKABLE void cancel();
    void subtitleChosen();
    QString resultPath() const { return last.path; }
    const GeneratedSubtitle &result() const { return last; }
    // Leaves the track, but stops offering it as the latest result.
    void forget() { last = {}; emit changed(); }
    bool saved() const { return !last.path.isEmpty() && last.path != last.cache; }
    QString resultTitle() const { return last.path.isEmpty() ? QString() : last.title(); }
    QString resultLanguage() const { return last.language; }
    // Some parts are in another language.
    bool resultMixed() const { return !last.parts.isEmpty(); }
    // Switches to the last result.
    void show();
    // The last job failed because it couldn't tell which language it heard.
    bool needsLanguage() const { return undecided; }
    Q_INVOKABLE void saveBeside();
    Q_INVOKABLE void saveTo(const QUrl &folder);
signals:
    void changed();
    void generated();
    // A job that failed on the GPU starts again on the processor. The time it took doesn't count.
    void retried(double seconds);
private:
    struct Job;
    TranscriptionModels &models;
    const PlaybackRecord *record;
    Attach attach;
    const QString helper, cache;
    GeneratedSubtitle last;
    QString media, message, failure;
    QVariantMap audio;
    double seconds = 0, origin = 0, fraction = -1;
    bool undecided = false, others = false;
    std::unique_ptr<Job> job;
    MediaProcess *child = nullptr;
    // About the video, and about loading or copying what was made for it.
    DriveQuestion asking;
    // Goes on if the video, the audio and the model are still the same.
    void check(const std::function<void()> &next);
    void stop(const QString &reason = {});
    void prepare();
    // Mono, or only what mono leaves out.
    void extract(bool difference = false);
    void decode();
    void finish(const QString &language, const QStringList &others);
    void reuse();
    void publish(const GeneratedSubtitle &result);
    void hand();
};
