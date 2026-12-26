#pragma once

#include "AudioPalette.h"
#include "AudioSpectrum.h"
#include "Playback.h"
#include <QPointer>
#include <QQuickPaintedItem>

// Settings previews use the same painter without attaching a playback session.
class AudioVisualizer : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(Playback *player READ player WRITE setPlayer)
    Q_PROPERTY(QString style MEMBER style NOTIFY styleChanged)
    Q_PROPERTY(QString intensity MEMBER intensity NOTIFY intensityChanged)
    Q_PROPERTY(QString title MEMBER title NOTIFY titleChanged)
    Q_PROPERTY(AudioPalette *colors READ colors WRITE setColors)
    Q_PROPERTY(bool running READ running WRITE setRunning NOTIFY runningChanged)
    Q_PROPERTY(float level READ level NOTIFY frameChanged)
public:
    AudioVisualizer();
    ~AudioVisualizer() override;
    Playback *player() const { return playback; }
    void setPlayer(Playback *value);
    AudioPalette *colors() const { return tones; }
    void setColors(AudioPalette *value);
    bool running() const { return timer.isActive(); }
    void setRunning(bool active);
    float level() const { return spectrum.level; }
    void paint(QPainter *painter) override;
signals:
    void styleChanged();
    void intensityChanged();
    void titleChanged();
    void runningChanged();
    void frameChanged();
private:
    void paintScene(QPainter &painter);
    void refreshTrack();
    void advance();
    void requestSamples(double at);

    Playback *playback = nullptr;
    QPointer<AudioPalette> tones;
    QImage canvas;
    QString style, intensity, title;
    QTimer timer;
    QElapsedTimer positionClock;
    double position = -1, time = 0, progress = 0;
    QStringList input;
    MediaProcess *decoder = nullptr;
    QByteArray samples;
    double start = -1, pending = -1, lastSampleTime = -1;
    AudioSpectrum spectrum;
};
