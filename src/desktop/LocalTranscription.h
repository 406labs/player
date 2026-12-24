#pragma once
#include "TranscriptionModels.h"
#include <QTemporaryDir>
#include <memory>

class QProcess;

class LocalTranscription final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(QString track READ track NOTIFY changed)
    Q_PROPERTY(QString unavailable READ unavailable NOTIFY changed)
    Q_PROPERTY(QVariantList languages READ languages CONSTANT)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY changed)
public:
    explicit LocalTranscription(TranscriptionModels &models, QString helper = {}, QString cache = {});
    ~LocalTranscription() override;
    void setSource(const QString &video, bool hasVideo, double duration, const QVariantList &tracks);
    void clear();
    bool available() const { return unavailable().isEmpty(); }
    QString unavailable() const;
    QString track() const { return audio.value("label").toString(); }
    QVariantList languages() const;
    bool busy() const { return bool(job); }
    QString status() const { return message; }
    QString error() const { return failure; }
    double progress() const { return fraction; }
    Q_INVOKABLE void start(const QString &model, bool enhanced, const QString &language);
    Q_INVOKABLE void cancel();
signals:
    void changed();
    void generated();
private:
    struct Job;
    TranscriptionModels &models;
    const QString helper, cache;
    QString media, message, failure;
    QVariantMap audio;
    double seconds = 0, fraction = -1;
    std::unique_ptr<Job> job;
    QProcess *child = nullptr;
    bool current() const;
    void stop(const QString &reason = {});
    void extract();
    void decode();
    void finish(const QString &language);
};
