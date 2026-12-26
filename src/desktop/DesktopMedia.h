#pragma once
#include "MediaProcess.h"

#include <QElapsedTimer>
#include <QImage>
#include <QObject>
#include <QString>
#include <cmath>
#include <memory>

class Playback;
class QWindow;
class DesktopMedia;

enum class MediaCommand { Play, Pause, Toggle, Previous, Next, Seek, Skip, Volume, Rate };

struct DesktopMediaState {
    QString title;
    QImage artwork;
    double position = 0, duration = 0, rate = 1;
    int volume = 0;
    bool loaded = false, paused = false, video = false, previous = false, next = false;

    bool inhibitSleep() const { return loaded && video && !paused; }
    bool accepts(MediaCommand action) const {
        if (action == MediaCommand::Volume) return true;
        if (!loaded) return false;
        switch (action) {
        case MediaCommand::Previous: return previous;
        case MediaCommand::Next: return next;
        case MediaCommand::Play: return paused;
        case MediaCommand::Pause: return !paused;
        case MediaCommand::Seek:
        case MediaCommand::Skip: return duration > 0;
        default: return true;
        }
    }
    bool sameMetadata(const DesktopMediaState &other) const {
        return loaded == other.loaded && title == other.title && video == other.video &&
            duration == other.duration && rate == other.rate && paused == other.paused && previous == other.previous &&
            next == other.next && volume == other.volume && artwork.cacheKey() == other.artwork.cacheKey();
    }
    // The system extrapolates from the last published timestamp during playback.
    bool jumped(double currentPosition, double elapsed) const {
        const double projected = position + (paused ? 0 : elapsed * rate);
        return loaded && std::abs(projected - currentPosition) > (paused ? .001 : .5);
    }
};

struct DesktopMediaBackend {
    virtual ~DesktopMediaBackend() = default;
    virtual void publish(const DesktopMediaState &state, bool seeked) = 0;
    // Backends that show artwork get a still of each file once it is ready.
    virtual bool showsArtwork() const { return false; }
    static std::unique_ptr<DesktopMediaBackend> create(DesktopMedia &controller, QWindow &window);
};

class DesktopMedia final : public QObject {
public:
    DesktopMedia(Playback &player, QWindow &window, bool enabled);
    ~DesktopMedia() override;
    void command(MediaCommand action, double value = 0);
    double position() const;

private:
    void refresh();
    void requestArtwork(const QString &file, double seconds);
    Playback &player;
    MediaProcess still;
    QString artworkFile;
    QImage artwork;
    DesktopMediaState published;
    QElapsedTimer clock;
    std::unique_ptr<DesktopMediaBackend> backend;
};
