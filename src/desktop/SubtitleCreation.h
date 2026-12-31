#pragma once
#include "LocalTranscription.h"
#include "LocalTranslation.h"
#include "SubtitleTurn.h"
#include <QElapsedTimer>

// Decides how to get subtitles in the language someone asked for, then runs
// the steps: transcribe the audio, translate a text track, or both.
class SubtitleCreation final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(QVariantList targets READ targets NOTIFY changed)
    Q_PROPERTY(QString target READ target WRITE setTarget NOTIFY changed)
    Q_PROPERTY(QVariantList sources READ sources NOTIFY changed)
    Q_PROPERTY(QString source READ source WRITE setSource NOTIFY changed)
    Q_PROPERTY(QVariantList refused READ refused NOTIFY changed)
    Q_PROPERTY(QVariantMap existing READ existing NOTIFY changed)
    Q_PROPERTY(QVariantList languages READ languages NOTIFY changed)
    Q_PROPERTY(QString language READ language WRITE setLanguage NOTIFY changed)
    Q_PROPERTY(QString chosenLanguage READ chosenLanguage NOTIFY changed)
    Q_PROPERTY(QString labeledLanguage READ labeledLanguage NOTIFY changed)
    Q_PROPERTY(QString detectedLanguage READ detectedLanguage NOTIFY changed)
    Q_PROPERTY(bool detecting READ detecting NOTIFY changed)
    Q_PROPERTY(bool unsure READ unsure NOTIFY changed)
    Q_PROPERTY(bool asksLanguage READ asksLanguage NOTIFY changed)
    Q_PROPERTY(QVariantList qualities READ qualities NOTIFY changed)
    Q_PROPERTY(QString model READ model NOTIFY changed)
    Q_PROPERTY(QString modelName READ modelName NOTIFY changed)
    Q_PROPERTY(bool transcribes READ transcribes NOTIFY changed)
    Q_PROPERTY(QString plan READ plan NOTIFY changed)
    Q_PROPERTY(QString effort READ effort NOTIFY changed)
    Q_PROPERTY(QString memoryWarning READ memoryWarning NOTIFY changed)
    Q_PROPERTY(QString issue READ issue NOTIFY changed)
    Q_PROPERTY(QVariantMap missing READ missing NOTIFY changed)
    Q_PROPERTY(QString suggestion READ suggestion NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(double overall READ overall NOTIFY changed)
    Q_PROPERTY(QString activity READ activity NOTIFY changed)
    Q_PROPERTY(QString stage READ stage NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY changed)
    Q_PROPERTY(QString timeLeft READ timeLeft NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(bool needsLanguage READ needsLanguage NOTIFY changed)
public:
    using Memory = std::function<qint64()>;
    // With a turn, a job waits until the queue has finished its current video.
    SubtitleCreation(LocalTranscription &transcription, LocalTranslation &translation, TranscriptionModels &speech,
                     TranscriptionModels &translators, Memory memory = {}, SubtitleTurn *turn = nullptr);
    ~SubtitleCreation() override;
    // Whose turn a job waits for from now on, if any.
    void setTurn(SubtitleTurn *turn);
    void setMedia(const QString &video, bool hasVideo, const QVariantList &audio, const QVariantList &subtitles);
    void clear();
    void subtitleChosen();

    // Text with a language on its label needs no question about it.
    bool asksLanguage() const;
    // Finds out which language unlabeled subtitles are in, if the detector is there. True
    // while it's reading them. Then comes identified().
    Q_INVOKABLE bool identify();
    bool available() const { return !sources().isEmpty(); }
    QVariantList targets() const;
    QString target() const { return to; }
    void setTarget(const QString &code);
    QVariantList sources() const;
    // The other subtitle tracks, and why they can't be the source.
    QVariantList refused() const;
    // The subtitles this video already has in the target language, if any: the ones on screen,
    // or else the ones to turn on. Signs, forced lines and unknown languages don't count.
    QVariantMap existing() const;
    QString source() const { return from; }
    void setSource(const QString &key);
    QVariantList languages() const;
    // The language of the source: what its track says, unless someone
    // corrected it. "auto" when nobody knows.
    QString language() const;
    void setLanguage(const QString &code);
    // Where that comes from. A language someone chose, one that Player found in the text and one
    // on the label look the same otherwise. Empty when that isn't where.
    QString chosenLanguage() const { return spoken; }
    // What the video says about its sound.
    QString labeledLanguage() const;
    QString detectedLanguage() const;
    // Player is still reading these subtitles.
    bool detecting() const;
    // It has read them and can't tell, or the label says something else.
    bool unsure() const;
    QVariantList qualities() const { return speech.offered(); }
    // Can be one of the qualities, the model picked in Settings or, to avoid
    // a download, another that's on disk.
    QString model() const;
    QString modelName() const { return speech.find(model())->name; }
    Q_INVOKABLE void chooseModel(const QString &id);
    bool transcribes() const { return from == audioSource; }
    // Whether the source has to be translated once it's text.
    bool translates() const;
    QString plan() const;
    QString effort() const;
    QString memoryWarning() const;
    QString issue() const;
    QVariantMap missing() const;
    // Whether a track has all the dialogue in this language.
    bool has(const QString &language) const;
    // Whether this is one of the sources.
    bool offers(const QString &key) const;
    // The first text track that says no language and hasn't been read yet.
    QVariantMap unlabeled() const;
    // The best text track to translate, in any language but the target or in this one.
    QString textSource(const QString &language = {}) const;
    // The preferred language, when no track has it.
    QString suggestion() const;
    bool busy() const { return bool(job); }
    // The job hasn't started yet, because it's another video's turn.
    bool waiting() const { return job && job->step == Step::Wait; }
    // Its subtitles are switched on, as nobody has chosen others since it started.
    bool switches() const { return job && job->select; }
    // The model files that someone agreed to download for this job.
    QStringList approved() const { return job ? job->approved : QStringList(); }
    // "Step 1 of 2", when there are two.
    QString stage() const;
    // What it's doing, such as "Transcribing…", and the same after the stage.
    QString activity() const;
    QString status() const;
    double progress() const;
    // The same over both steps, when there can be two. Negative during a download.
    double overall() const;
    QString timeLeft() const;
    // The seconds this job has worked, or the last one did, without downloads.
    // Without attempts that failed on the GPU and ran again on the processor.
    double worked() const { return ran.isValid() ? std::max(0., ran.elapsed() / 1000. - wasted) : 0; }
    // Seconds as "About 5 min left". Nothing for a negative number.
    static QString timeText(double seconds);
    // Languages by name, for a list to choose from.
    static QVariantList named(QStringList codes);
    // Adds up the files that several choices are missing.
    static QVariantMap together(const QList<QVariantMap> &files);
    QString error() const { return failure; }
    bool needsLanguage() const { return askLanguage; }
    // Sets up the translation of what's in another language in the last transcript.
    Q_INVOKABLE void translateRest();
    // Goes back to what Player suggests for this video.
    Q_INVOKABLE void reset();
    // Checks how much memory is free.
    Q_INVOKABLE void refresh();
    // Approved lists the model files the user agreed to download.
    Q_INVOKABLE void start(const QStringList &approved = {});
    Q_INVOKABLE void cancel();
signals:
    void changed();
    void created();
    void identified();
private:
    enum class Step { Wait, Download, Transcribe, Translate };
    struct Job {
        QString source, from, to, model;
        QVariantMap track;
        // Someone chose the language by hand.
        bool select = true, enhanced = false, certain = false;
        Step step = Step::Download;
        QStringList approved;
        QList<TranscriptionModels *> fetched;
        // The one downloading for this job. Settings can use the other.
        TranscriptionModels *fetching = nullptr;
    };
    static const QString audioSource;
    LocalTranscription &transcription;
    LocalTranslation &translation;
    TranscriptionModels &speech, &translators;
    const Memory memory;
    SubtitleTurn *turn = nullptr;
    QString media, from, to, spoken, picked, failure;
    QVariantMap audio;
    QVariantList subtitles;
    // The language that a track turned out to be in. Empty when Player couldn't tell.
    QHash<QString, QString> written;
    MediaProcess *reader = nullptr;
    std::unique_ptr<Job> job;
    qint64 freeMemory = -1;
    bool askLanguage = false, queued = false, chosen = false;
    // When this step first reported progress, and how far along it was.
    QElapsedTimer clock;
    double since = -1;
    // Since the job had something to show for it.
    QElapsedTimer ran;
    double wasted = 0;
    void forget(double seconds);
    QVariantMap track(const QString &key) const;
    void learn(const QString &key, const QString &language);
    void relabel();
    // Whether the source can be a track. It has to be text, and not in the target language already.
    bool useful(const QVariantMap &track) const;
    // Whether scenes in other languages can be translated too, without a download.
    bool translatesRest() const;
    // Whether the running job has got to such scenes and translates them afterwards.
    bool translatesOthers() const;
    QString suggestedSource() const;
    QString suggestedTarget() const;
    // Another source or spoken language can leave the target impossible.
    void keepTarget();
    void check();
    void prepare();
    void advance();
    void transcribe();
    void translate(const QVariantMap &track, const QString &language);
    void begin(Step step);
    void stop(const QString &reason = {});
};
