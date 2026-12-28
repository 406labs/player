#pragma once

#include "MediaExtraction.h"
#include "WaveformBuffer.h"
#include "MediaProcess.h"
#include <QElapsedTimer>
#include <QObject>
#include <QTimer>
#include <QVariant>
#include <optional>
#include <utility>

class Playback;

// Peaks and sound starts of the selected audio track around the visible range.
// Buffers hold source times, so changing the audio offset only moves the drawing.
class AudioWaveform final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
public:
    explicit AudioWaveform(Playback &player);
    ~AudioWaveform() override;
    QString status() const { return message; }
    bool ready() const { return !cache.isEmpty(); }
    Q_INVOKABLE void waveform(double start, double span);
    Q_INVOKABLE void stop();
    Q_INVOKABLE QVariantList peaks(double start, double span, int bins) const;
    // Adjusts a change of offset so a nearby sound starts at the current position.
    Q_INVOKABLE double snap(double delta, double tolerance) const;
    // Sound starts on either side of a playback time, with the offset applied.
    QList<double> soundsAround(double time) const;
    void clear();
signals:
    void changed();
private:
    void cancel();
    void decode();
    void refresh();
    void receive(const QByteArray &data);
    bool begun(bool complete);
    void publish(bool complete = false);
    void finish(MediaExtraction::Outcome outcome);
    void say(const QString &text);
    bool failed(const WaveformBuffer::Piece &piece, bool fresh) const;
    std::pair<double, double> view() const;
    bool visible() const;

    struct Reading {
        WaveformBuffer::Piece piece;
        bool fresh; // Starts a new buffer, which is added with its first samples.
        QByteArray rest;
        QList<double> bins; // Not in the buffer yet.
        bool checked = false; // For sound missing at the beginning.
    };
    // A part that couldn't be read. It's left alone for a while, as each movement of the view asks again.
    struct Failure {
        double start, end;
        QString text;
        QElapsedTimer since;
    };
    Playback &player;
    MediaProcess *process = nullptr;
    QTimer debounce;
    QString key, message;
    QList<WaveformBuffer> cache; // The last one is on screen.
    std::optional<Reading> reading;
    std::optional<Failure> failure;
    QElapsedTimer published;
    double back = 0; // How far before a piece FFmpeg starts to read, in this track.
    double delay = 0, desiredStart = 0, desiredSpan = 0;
};
