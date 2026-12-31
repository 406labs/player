#pragma once
#include "SubtitleQueue.h"

// The videos someone chose, before anything starts: what each one's subtitles would be made from,
// and what that needs. The form shows it the way it shows the open video's SubtitleCreation.
class SubtitleBatch final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(QString title READ title NOTIFY changed)
    Q_PROPERTY(QString summary READ summary NOTIFY changed)
    Q_PROPERTY(QVariantList videos READ rows NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(bool reading READ reading NOTIFY changed)
    Q_PROPERTY(QVariantMap leftOut READ leftOut NOTIFY changed)
    Q_PROPERTY(bool unread READ unread NOTIFY changed)
    // The same names as in SubtitleCreation.
    Q_PROPERTY(QVariantList targets READ targets NOTIFY changed)
    Q_PROPERTY(QString target READ target WRITE setTarget NOTIFY changed)
    Q_PROPERTY(QVariantList sources READ sources NOTIFY changed)
    Q_PROPERTY(QString source READ source WRITE setSource NOTIFY changed)
    Q_PROPERTY(QVariantList languages READ languages CONSTANT)
    Q_PROPERTY(QString language READ language WRITE setLanguage NOTIFY changed)
    Q_PROPERTY(bool asksLanguage READ asksLanguage NOTIFY changed)
    Q_PROPERTY(QVariantList qualities READ qualities NOTIFY changed)
    Q_PROPERTY(QString model READ model NOTIFY changed)
    Q_PROPERTY(QString modelName READ modelName NOTIFY changed)
    Q_PROPERTY(bool transcribes READ transcribes NOTIFY changed)
    Q_PROPERTY(QString plan READ plan NOTIFY changed)
    Q_PROPERTY(QString memoryWarning READ memoryWarning NOTIFY changed)
    Q_PROPERTY(QString issue READ issue NOTIFY changed)
    Q_PROPERTY(QVariantMap missing READ missing NOTIFY changed)
public:
    using State = SubtitleQueue::State;
    // The show a video belongs to, if its name says so.
    using Show = std::function<QString(const QString &video)>;
    SubtitleBatch(SubtitleQueue &queue, TranscriptionModels &speech, TranscriptionModels &translators,
                  LocalTranslation::Detector detector = {}, Show show = {}, SubtitleCreation::Memory memory = {});
    ~SubtitleBatch() override;

    // Starts over with these videos, and reads what's in them.
    Q_INVOKABLE void open(const QStringList &files);
    Q_INVOKABLE void clear();
    // Changes one video: 0 for what the form says, then its sources, and the last one leaves it out.
    Q_INVOKABLE void choose(int video, int choice);
    // Hands the videos to the queue. Approved lists the model files the user agreed to download.
    Q_INVOKABLE void start(const QStringList &approved = {});
    // Checks how much memory is free.
    Q_INVOKABLE void refresh();
    // The language detector may have arrived.
    Q_INVOKABLE bool identify() { later(); return false; }

    bool available() const { return !videos.isEmpty(); }
    // "Saltwater Clocks · 6 videos"
    QString title() const;
    // "3 from subtitles · 2 from audio · 1 already in English"
    QString summary() const;
    QVariantList rows() const;
    // How many will get subtitles.
    int count() const;
    bool reading() const { return next >= 0; }
    // The ones that can't, with the reason. The ones that already have subtitles aren't a problem.
    QVariantMap leftOut() const;
    // Some subtitles don't say their language, and the detector isn't here to find out.
    bool unread() const;
    QVariantList targets() const;
    QString target() const { return to; }
    void setTarget(const QString &code);
    // "" decides for each video, "audio", or the language of the subtitles to translate.
    QVariantList sources() const;
    QString source() const { return from; }
    void setSource(const QString &key);
    QVariantList languages() const { return transcription.languages(); }
    QString language() const { return spoken.isEmpty() ? QStringLiteral("auto") : spoken; }
    void setLanguage(const QString &code);
    // Each video can say what's spoken. This is for when it's wrong, or to save listening.
    bool asksLanguage() const { return from == "audio" && transcribes(); }
    QVariantList qualities() const { return speech.offered(); }
    QString model() const;
    QString modelName() const { return speech.find(model())->name; }
    Q_INVOKABLE void chooseModel(const QString &id);
    bool transcribes() const;
    QString plan() const;
    QString memoryWarning() const;
    QString issue() const;
    QVariantMap missing() const;
signals:
    void changed();
    // The queue has the videos now. The form can let go of them.
    void started();
private:
    struct Video {
        QString file;
        PlaybackRecord record;
        VideoTracks tracks;
        bool read = false;
        // What someone chose for this one: the key of a source, or to leave it out.
        QString source = {};
        bool out = false;
        // What that comes to. Unsure is when only the text can tell, once it's this one's turn.
        State state = State::Waiting;
        bool unsure = false, unread = false, listens = false, translates = false;
        QString made = {}, note = {}, model = {}, warning = {}, heard = {};
        QVariantList sources = {}, refused = {};
        // The languages of the subtitles that can be translated.
        QStringList written = {};
        bool ready() const { return read && !out && state == State::Waiting; }
    };
    SubtitleQueue &queue;
    TranscriptionModels &speech, &translators;
    const Show show;
    // For one video after the other. They never start anything.
    PlaybackRecord record;
    LocalTranscription transcription;
    LocalTranslation translation;
    SubtitleCreation creation;
    QList<Video> videos;
    QString to, from, spoken, picked;
    // The video being read, or -1.
    qsizetype next = -1;
    MediaProcess *probe = nullptr;
    DriveQuestion asking;
    bool queued = false;
    void read();
    void later();
    void weighAll();
    void weigh(Video &video);
    // Lets go of the last video.
    void rest() { creation.setMedia({}, false, {}, {}); }
    SubtitleQueue::Choice choice(const Video &video) const;
    int tally(const std::function<bool(const Video &)> &test) const;
};
