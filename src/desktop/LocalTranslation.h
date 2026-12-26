#pragma once
#include "MediaProcess.h"
#include "PlaybackStore.h"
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
    using Attach = std::function<bool(const GeneratedSubtitle &, bool)>;
    LocalTranslation(TranscriptionModels &models, const PlaybackRecord &record, Attach attach,
                     QString helper = {}, QString cache = {});
    ~LocalTranslation() override;
    void setSource(const QString &video, const QVariantList &tracks);
    void subtitleChosen();
    void clear();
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
    // The model has to be on disk already.
    void start(const QVariantMap &track, const QString &from, const QString &to, bool select = true);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void saveBeside();
    Q_INVOKABLE void saveTo(const QUrl &folder);
signals:
    void changed();
    void translated();
private:
    struct Job;
    TranscriptionModels &models;
    const PlaybackRecord &record;
    const Attach attach;
    const QString helper, cache;
    QString media, message, failure;
    QVariantMap selected;
    GeneratedSubtitle last;
    std::unique_ptr<Job> job;
    MediaProcess *extractor = nullptr;
    WhisperProcess *process = nullptr;
    void stop(const QString &reason = {});
    void prepare();
    void translate(const QByteArray &source);
    void finish();
};
