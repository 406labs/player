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
    Q_PROPERTY(bool autoBreak MEMBER autoBreak NOTIFY optionsChanged)
    Q_PROPERTY(bool autoOutro MEMBER autoOutro NOTIFY optionsChanged)
    Q_PROPERTY(int limit MEMBER limit NOTIFY limitChanged)
    Q_PROPERTY(QString used READ used NOTIFY usedChanged)
    Q_PROPERTY(int active READ active NOTIFY activeChanged)
    Q_PROPERTY(int dismissed READ dismissed NOTIFY rangesChanged)
    Q_PROPERTY(bool hasBreaks READ hasBreaks NOTIFY rangesChanged)
    Q_PROPERTY(QVariantList ranges READ ranges NOTIFY rangesChanged)
public:
    explicit Segments(Playback &p, bool headless);
    ~Segments() override;
    QString used() const;
    // What kind of segment is playing: 1 intro, 2 outro, 4 break, or 0.
    int active() const { return current; }
    // The kinds that are hidden, added up. 4 means at least one break.
    int dismissed() const { return hidden | (breaks.isEmpty() ? 0 : 4); }
    bool hasBreaks() const;
    QVariantList ranges() const;
    Q_INVOKABLE void skip();
    // Hides intros or outros, or shows them again. Only the break that plays is hidden, but all come back.
    Q_INVOKABLE void toggle(int kind);
    Q_INVOKABLE void clear();
    Q_INVOKABLE void reset();
    // Smoke tests give the times themselves, because their videos are too short to compare.
    void assume(const QString &path, const QList<EpisodeAudio::Segment> &known);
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
    bool visible(const EpisodeAudio::Segment &segment) const;
    EpisodeAudio::Span range(const EpisodeAudio::Segment &segment) const;
    bool plays(const EpisodeAudio::Segment &segment) const;
    Playback &player;
    QString cache, older, key, dismissalKey;
    std::atomic_uint generation{0};
    QThreadPool queue;
    QList<EpisodeAudio::Segment> found;
    QHash<QString, QList<EpisodeAudio::Segment>> assumed;
    EpisodeAudio::Segment playing;
    // Times inside the breaks that are hidden, and inside the segments that were skipped.
    QVariantList breaks, skipped;
    double delay = 0;
    bool autoIntro = false, autoBreak = false, autoOutro = false;
    int limit = 100, current = 0, hidden = 0;
    qint64 bytes = 0;
};
