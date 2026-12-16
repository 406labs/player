#pragma once

#include <QObject>
#include <QProcess>
#include <QTimer>
#include <QVariant>
#include <optional>

class Playback;

// Peaks and sound starts of the selected audio track around the visible range.
// Buffers hold source times, so changing the audio offset only moves the drawing.
class AudioWaveform final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString status READ status NOTIFY changed)
public:
    // reach is how much audio to keep ready beyond each edge, in visible ranges.
    AudioWaveform(Playback &player, double reach);
    ~AudioWaveform() override;
    QString status() const { return message; }
    Q_INVOKABLE void waveform(double start, double span);
    Q_INVOKABLE void stop();
    Q_INVOKABLE QVariantList peaks(double start, double span, int bins) const;
    // Sound starts on either side of a playback time, with the offset applied.
    QList<double> soundsAround(double time) const;
    void clear();
signals:
    void changed();
private:
    void cancel();
    void decode();
    void refresh();

    struct Range {
        double start, length;
        bool covers(double from, double to) const {
            return (start == 0 || from >= start) && to <= start + length;
        }
    };
    struct Buffer {
        Range range;
        QList<double> bins, onsets;
    };
    Playback &player;
    const double reach;
    QProcess *process = nullptr;
    QTimer debounce;
    QString key, message;
    QList<Buffer> cache;
    std::optional<Range> pending;
    double delay = 0, desiredStart = 0, desiredSpan = 0;
};
