#pragma once
#include "EpisodeAudio.h"
#include <QHash>
#include <QObject>
#include <QThreadPool>
#include <QVariantList>

class Playback;

class Segments final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool autoIntro MEMBER autoIntro NOTIFY optionsChanged)
    Q_PROPERTY(bool autoOutro MEMBER autoOutro NOTIFY optionsChanged)
    Q_PROPERTY(int limit MEMBER limit NOTIFY limitChanged)
    Q_PROPERTY(QString used READ used NOTIFY usedChanged)
    Q_PROPERTY(int active READ active NOTIFY activeChanged)
    Q_PROPERTY(int dismissed MEMBER dismissed NOTIFY rangesChanged)
    Q_PROPERTY(QVariantList ranges READ ranges NOTIFY rangesChanged)
public:
    explicit Segments(Playback &p, bool headless);
    ~Segments() override;
    QString used() const;
    int active() const { return current; }
    QVariantList ranges() const;
    Q_INVOKABLE void skip();
    Q_INVOKABLE void toggle(int kind);
    Q_INVOKABLE void clear();
    Q_INVOKABLE void reset();
    // Smoke tests give the times themselves, because their videos are too short to compare.
    void assume(const QString &path, const EpisodeAudio::Result &known);
signals:
    void activeChanged();
    void rangesChanged();
    void optionsChanged();
    void limitChanged();
    void usedChanged();
private:
    void detect();
    void update();
    void maintain(bool clearAll);
    EpisodeAudio::Span range(int kind) const;
    Playback &player;
    QString cache, older, key, dismissalKey;
    std::atomic_uint generation{0};
    QThreadPool queue;
    EpisodeAudio::Result result;
    QHash<QString, EpisodeAudio::Result> assumed;
    double delay = 0;
    bool autoIntro = false, autoOutro = false;
    int limit = 100, current = 0, dismissed = 0, skipped = 0;
    qint64 bytes = 0;
};
