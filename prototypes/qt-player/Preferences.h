#pragma once

#include <QObject>
#include <QSettings>

class Playback;

class Preferences final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool rememberVolume MEMBER rememberVolume NOTIFY playbackChanged)
    Q_PROPERTY(bool previews MEMBER previews NOTIFY playbackChanged)
    Q_PROPERTY(bool rememberTrackChoices MEMBER rememberTrackChoices NOTIFY playbackChanged)
    Q_PROPERTY(QString subtitleFont MEMBER subtitleFont NOTIFY styleChanged)
    Q_PROPERTY(double subtitleSize MEMBER subtitleSize NOTIFY styleChanged)
    Q_PROPERTY(double subtitleOutline MEMBER subtitleOutline NOTIFY styleChanged)
    Q_PROPERTY(double subtitleBackground MEMBER subtitleBackground NOTIFY styleChanged)
    Q_PROPERTY(double subtitlePosition MEMBER subtitlePosition NOTIFY styleChanged)
    Q_PROPERTY(bool overrideASS MEMBER overrideASS NOTIFY styleChanged)
    Q_PROPERTY(bool supportsBackground MEMBER supportsBackground CONSTANT)
    Q_PROPERTY(double clearance MEMBER clearance NOTIFY clearanceChanged)
public:
    explicit Preferences(Playback &player);
    Q_INVOKABLE void resetSubtitles();
    Q_INVOKABLE void resetPlayback();
    Q_INVOKABLE QString trackSummary(bool audio) const;
    Q_INVOKABLE void clearTrackChoices();
signals:
    void playbackChanged();
    void styleChanged();
    void clearanceChanged();
private:
    void applyStyle();
    void applyPosition();

    Playback &player;
    QSettings settings;
    bool rememberVolume, previews, rememberTrackChoices;
    QString subtitleFont;
    double subtitleSize, subtitleOutline, subtitleBackground, subtitlePosition;
    bool overrideASS, supportsBackground;
    double clearance = 0;
};
