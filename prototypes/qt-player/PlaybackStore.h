#pragma once

#include <QJsonObject>
#include <QStringList>
#include <QVariantList>

struct PlaybackRecord {
    double position = 0;
    double duration = 0;
    QString audioKey, subtitleKey;
    QStringList externalSubtitles;
    QVariantList bookmarks;

    void updateProgress(double seconds, double length);
    double resumePosition() const;
    int percent() const;
    bool watched() const { return percent() == 100; }

    double delay(bool audio, const QString &key) const;
    void setDelay(bool audio, const QString &key, double seconds);
    double subtitleRate(const QString &key) const;

private:
    friend class PlaybackStore;
    QJsonObject data;
    QString loadedPath, storageKey;
    double legacyResume = 0;
};

// Stateless. Each caller (including history workers) uses its own QSettings instance.
class PlaybackStore {
public:
    PlaybackRecord load(const QString &file) const;
    bool save(const QString &file, const PlaybackRecord &record) const;
    static QString trackKey(bool audio, int id, int ffIndex, const QString &codec,
                            const QString &title, const QString &language,
                            const QString &externalFile = {});
};
