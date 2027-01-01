#pragma once
#include "DriveQuestion.h"
#include "MediaProcess.h"
#include "PlaybackStore.h"
#include "LanguageDetector.h"
#include "TranscriptionModels.h"
#include <functional>

class LocalTranslation final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList languages READ languages CONSTANT)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY changed)
    Q_PROPERTY(QString resultPath READ resultPath NOTIFY changed)
    Q_PROPERTY(QString resultTitle READ resultTitle NOTIFY changed)
    Q_PROPERTY(bool saved READ saved NOTIFY changed)
    Q_PROPERTY(bool resultSelected READ resultSelected NOTIFY changed)
public:
    using Attach = GeneratedSubtitle::Attach;
    // The language detector, or nothing while it isn't downloaded.
    using Detector = std::function<const LanguageDetector *()>;
    LocalTranslation(TranscriptionModels &models, const PlaybackRecord &record, Attach attach,
                     QString helper = {}, QString cache = {}, Detector detector = {});
    ~LocalTranslation() override;
    // The job goes on for another owner, who gets its subtitles from now on.
    void serve(const PlaybackRecord &record, Attach attach);
    void setSource(const QString &video, const QVariantList &tracks);
    void subtitleChosen();
    void clear();
    static bool textual(const QVariantMap &track);
    // Why a subtitle track can't be translated, if it can't.
    static QString issue(const QString &video, const QVariantMap &track);
    QVariantList languages() const;
    bool busy() const { return bool(job); }
    QString status() const;
    QString error() const { return failure; }
    double progress() const;
    QString resultPath() const { return last.path; }
    QString resultTitle() const { return last.path.isEmpty() ? QString() : last.title(); }
    bool resultSelected() const { return !last.id.isEmpty() && selected.value("translationId") == last.id; }
    // Leaves the track, but stops offering it as the latest result.
    void forget() { last = {}; emit changed(); }
    bool saved() const { return !last.path.isEmpty() && last.path != last.cache; }
    const LanguageDetector *detector() const { return find ? find() : nullptr; }
    // The model has to be on disk already. A certain language was heard or chosen by hand.
    // Otherwise it's what the track says, and the text itself decides if Player can tell.
    void start(const QVariantMap &track, const QString &from, const QString &to, bool select = true, bool certain = false);
    // The language the text seems to be in, from the last job.
    QString detected() const { return written; }
    // The last job stopped because nobody knows the language, or the label and the text disagree.
    bool needsLanguage() const { return ask; }
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void saveBeside();
    Q_INVOKABLE void saveTo(const QUrl &folder);
signals:
    void changed();
    void translated();
    // A job that failed on the GPU starts again on the processor. The time it took doesn't count.
    void retried(double seconds);
private:
    struct Job;
    TranscriptionModels &models;
    const PlaybackRecord *record;
    Attach attach;
    const QString helper, cache;
    const Detector find;
    QString media, message, failure, written;
    bool ask = false;
    QVariantMap selected;
    GeneratedSubtitle last;
    std::unique_ptr<Job> job;
    MediaProcess *extractor = nullptr;
    WhisperProcess *process = nullptr;
    // About the video and the subtitle file, and about loading or copying what was made for them.
    DriveQuestion asking;
    void stop(const QString &reason = {});
    void prepare();
    void translate(const QByteArray &source);
    // Starts the helper on the cues written to input. Again on the processor if the GPU failed.
    void run(const QString &input);
    // Sets the language of the text. False if there's nothing to translate, or no telling.
    bool identify();
    void finish();
    void publish(const QString &source);
    void hand();
};
