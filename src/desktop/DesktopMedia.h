#pragma once
#include "DriveQuestion.h"
#include "MediaArtwork.h"

#include "MediaCommand.h"
#include <QElapsedTimer>
#include <QImage>
#include <QObject>
#include <QString>
#include <QVariantMap>
#include <cmath>
#include <functional>
#include <memory>

class Playback;
class QWindow;
class DesktopMedia;

struct DesktopMediaState {
    QString path;
    QString title;
    QImage artwork;
    double position = 0, duration = 0, rate = 1;
    int volume = 0;
    bool loaded = false, paused = false, video = false, previous = false, next = false;
    // Nothing is open, and Play continues the last video from History.
    bool resumable = false;
    // The Play/Pause key continues the last video, which has this title. Where the system allows it, that
    // also works while Player is closed.
    bool continues = false;
    QString lastVideo;

    // Whether Play/Pause does something, so the system may send the key here.
    bool playable() const { return loaded || resumable; }
    bool inhibitSleep() const { return loaded && video && !paused; }
    bool accepts(MediaCommand action) const {
        if (action == MediaCommand::Volume) return true;
        if (resumable) return action == MediaCommand::Play || action == MediaCommand::Toggle;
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
    // Whether it's the same file, still open or still waiting. Two files can share a title.
    bool sameTrack(const DesktopMediaState &other) const { return path == other.path && loaded == other.loaded; }
    bool sameMetadata(const DesktopMediaState &other) const {
        return sameTrack(other) && resumable == other.resumable && title == other.title && video == other.video &&
            duration == other.duration && rate == other.rate && paused == other.paused && previous == other.previous &&
            next == other.next && volume == other.volume && artwork.cacheKey() == other.artwork.cacheKey() &&
            continues == other.continues && lastVideo == other.lastVideo;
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
    // Shows the window when the key starts a video.
    virtual void bringForward(QWindow &window);
    // Backends that show artwork get a still of each file once it is ready.
    virtual bool showsArtwork() const { return false; }
    static std::unique_ptr<DesktopMediaBackend> create(DesktopMedia &controller, QWindow &window);
};

// Shows the window above the others and gives it the keyboard, as far as the system allows.
void bringForward(QWindow &window);

class DesktopMedia final : public QObject {
public:
    using Backend = std::function<std::unique_ptr<DesktopMediaBackend>(DesktopMedia &, QWindow &)>;
    // Without a backend, as in headless runs, Player never claims system playback or keeps the display awake.
    DesktopMedia(Playback &player, QWindow &window, const Backend &create);
    ~DesktopMedia() override;
    void command(MediaCommand action, double value = 0);
    // Shows the window when something in it needs an answer, as after a media key.
    void bringForward();
    // The key has opened Player, so the last video continues as soon as History can tell whether it's there.
    void continueLast();
    double position() const;
    // The last video, paused where it continues, or a state that isn't playable without one.
    DesktopMediaState last() const;

private:
    void refresh();
    void resume();
    void toggle();
    void historyChanged();
    void requestArtwork(const QString &file, double seconds);
    Playback &player;
    QWindow &window;
    DriveQuestion looking;
    MediaArtwork artwork{[this] { refresh(); }};
    DesktopMediaState published;
    QElapsedTimer clock;
    // The key has opened a video that hasn't loaded yet.
    bool showWhenLoaded = false;
    // The last video in History when the key opened Player, while its folder is still being read.
    QVariantMap awaited;
    std::unique_ptr<DesktopMediaBackend> backend;
};
