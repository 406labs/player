#pragma once

#include <QByteArray>
#include <QObject>
#include <QVariantMap>
#include "AudioEqualizer.h"
#include "DelayedSettings.h"
#include "DriveQuestion.h"

class Playback;

class Preferences final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap appearance MEMBER appearance NOTIFY appearanceChanged)
    Q_PROPERTY(QVariantMap controller MEMBER controller NOTIFY controllerChanged)
    Q_PROPERTY(int quality MEMBER quality NOTIFY qualityChanged)
    Q_PROPERTY(QString audioView MEMBER audioView NOTIFY playbackChanged)
    Q_PROPERTY(QString audioColors MEMBER audioColors NOTIFY playbackChanged)
    Q_PROPERTY(QString audioIntensity MEMBER audioIntensity NOTIFY playbackChanged)
    Q_PROPERTY(int crossfade MEMBER crossfade NOTIFY playbackChanged)
    Q_PROPERTY(QString equalizer MEMBER equalizer NOTIFY playbackChanged)
    // Brings each video to a common loudness, measured in the background.
    Q_PROPERTY(bool evenLoudness MEMBER evenLoudness NOTIFY playbackChanged)
    // Custom keeps its own levels while a preset is in use.
    Q_PROPERTY(QVariantList customBands READ customBands NOTIFY playbackChanged)
    Q_PROPERTY(bool softwareVideo MEMBER softwareVideo NOTIFY softwareVideoChanged)
    Q_PROPERTY(bool rememberVolume MEMBER rememberVolume NOTIFY playbackChanged)
    Q_PROPERTY(bool previews MEMBER previews NOTIFY playbackChanged)
    Q_PROPERTY(bool rememberAspect MEMBER rememberAspect NOTIFY playbackChanged)
    // The system's Play/Pause key continues the last video while Player shows History.
    Q_PROPERTY(bool keyContinues MEMBER keyContinues NOTIFY playbackChanged)
    Q_PROPERTY(QString screenshotFolder READ screenshotFolder WRITE setScreenshotFolder NOTIFY screenshotFolderChanged)
    Q_PROPERTY(bool customScreenshotFolder READ customScreenshotFolder NOTIFY screenshotFolderChanged)
    // Where clips exported straight from the menu go.
    Q_PROPERTY(QString clipFolder READ clipFolder WRITE setClipFolder NOTIFY clipFolderChanged)
    Q_PROPERTY(bool customClipFolder READ customClipFolder NOTIFY clipFolderChanged)
    Q_PROPERTY(bool rememberAudioChoice MEMBER rememberAudioChoice NOTIFY playbackChanged)
    Q_PROPERTY(bool rememberSubtitleChoice MEMBER rememberSubtitleChoice NOTIFY playbackChanged)
    Q_PROPERTY(QStringList subtitleLanguages READ subtitleLanguages CONSTANT)
    Q_PROPERTY(int subtitleLanguage READ subtitleLanguage WRITE setSubtitleLanguage NOTIFY subtitleLanguageChanged)
    Q_PROPERTY(QString subtitleFont MEMBER subtitleFont NOTIFY styleChanged)
    Q_PROPERTY(double subtitleSize MEMBER subtitleSize NOTIFY styleChanged)
    Q_PROPERTY(double subtitleOutline MEMBER subtitleOutline NOTIFY styleChanged)
    Q_PROPERTY(double subtitleBackground MEMBER subtitleBackground NOTIFY styleChanged)
    Q_PROPERTY(double subtitlePosition MEMBER subtitlePosition NOTIFY styleChanged)
    Q_PROPERTY(bool overrideASS MEMBER overrideASS NOTIFY styleChanged)
    Q_PROPERTY(bool supportsBackground MEMBER supportsBackground CONSTANT)
    Q_PROPERTY(bool floatingControls MEMBER floatingControls NOTIFY floatingControlsChanged)
    Q_PROPERTY(double clearance MEMBER clearance NOTIFY clearanceChanged)
    // The band at the top that overlays such as notices take while the controls show, in percent of the height. The
    // second subtitle stays below it.
    Q_PROPERTY(double topClearance MEMBER topClearance NOTIFY clearanceChanged)
    // The picture's width over its height, which decides where long second-subtitle lines wrap.
    Q_PROPERTY(double pictureAspect MEMBER pictureAspect NOTIFY clearanceChanged)
public:
    explicit Preferences(Playback &player);
    void powerSourceChanged(bool battery);
    Q_INVOKABLE void resetSubtitleAppearance();
    // Each covers what this class keeps for one Settings tab.
    Q_INVOKABLE void restoreVideo();
    Q_INVOKABLE void restoreAudio();
    Q_INVOKABLE void restoreSubtitles();
    Q_INVOKABLE void chooseScreenshotFolder();
    QString screenshotFolder();
    bool customScreenshotFolder() const { return !screenshotOverride.isEmpty(); }
    void setScreenshotFolder(const QString &folder);
    Q_INVOKABLE void chooseClipFolder();
    QString clipFolder() const;
    bool customClipFolder() const { return !clipOverride.isEmpty(); }
    void setClipFolder(const QString &folder);
    // Moving a band switches to Custom, so the listener hears the change.
    Q_INVOKABLE void setCustomBand(int band, int gain);
    Q_INVOKABLE void resetCustomBands();
    Q_INVOKABLE QString trackSummary(bool audio) const;
    Q_INVOKABLE void clearTrackChoice(bool audio);
    QStringList subtitleLanguages() const;
    int subtitleLanguage() const;
    void setSubtitleLanguage(int index);
    Q_INVOKABLE int subtitleSearchLanguage() const;
signals:
    void appearanceChanged();
    void controllerChanged();
    void qualityChanged();
    void softwareVideoChanged();
    void playbackChanged();
    void subtitleLanguageChanged();
    void screenshotFolderChanged();
    void clipFolderChanged();
    void styleChanged();
    void floatingControlsChanged();
    void clearanceChanged();
private:
    bool applyProfile(bool efficient);
    QVariantList customBands() const;
    void applyEqualizer();
    QVariantMap appearance, controller;
    int quality = 0, activeProfile = -1;
    bool softwareVideo = false;
    void applyStyle();
    void applyPosition();

    Playback &player;
    DelayedSettings settings;
    QString screenshotOverride, clipOverride;
    // Where screenshots go unless a folder is chosen, as far as Player knows.
    QString usualScreenshots = QDir::toNativeSeparators(QDir::homePath());
    DriveQuestion looking;
    bool rememberVolume, previews, rememberAudioChoice, rememberSubtitleChoice, rememberAspect, keyContinues;
    bool evenLoudness = false;
    QString audioView, audioColors, audioIntensity;
    int crossfade = 0;
    QString equalizer;
    AudioEqualizer::Levels custom{};
    QString subtitleFont;
    double subtitleSize, subtitleOutline, subtitleBackground, subtitlePosition;
    bool overrideASS, supportsBackground;
    bool floatingControls = false;
    double clearance = 0, topClearance = 0, pictureAspect = 16. / 9;
    // The second subtitle's last line, whose rows decide how far down its bottom goes.
    QString secondText;
    int secondRows() const;
    double appliedPosition = -1, appliedTopPosition = 0;
    QByteArray appliedASSMode;
};
