#include "DesktopMedia.h"
#include "History.h"
#include "Playback.h"
#include <QFileInfo>
#include <QWindow>

void bringForward(QWindow &window) {
    if (window.windowStates().testFlag(Qt::WindowMinimized)) window.showNormal();
    window.raise();
    window.requestActivate();
}

DesktopMedia::DesktopMedia(Playback &player, QWindow &window, const Backend &create) : player(player), window(window) {
    if (!create) return;
    backend = create(*this, window);
    still.setStandardErrorFile(MediaProcess::nullDevice());
    connect(&still, &MediaProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        const QImage image = status == QProcess::NormalExit && code == 0
            ? QImage::fromData(still.readAllStandardOutput(), "JPEG") : QImage();
        if (image.isNull()) return;
        artwork = image;
        refresh();
    });
    for (auto signal : {&Playback::changed, &Playback::tracksChanged, &Playback::continuationChanged,
                        &Playback::folderChanged, &Playback::volumeChanged, &Playback::speedChanged})
        connect(&player, signal, this, &DesktopMedia::refresh);
    refresh();
}

DesktopMedia::~DesktopMedia() {
    still.disconnect(this);
    still.kill();
    still.waitForFinished(1000);
}

// One still per file, from the same spot History shows for an unwatched file.
void DesktopMedia::requestArtwork(const QString &file, double seconds) {
    if (file == artworkFile) return;
    // A killed extraction finishes as a crash, so its partial output is never used.
    still.kill();
    still.waitForFinished(1000);
    artworkFile = file;
    artwork = {};
    if (!file.isEmpty()) still.start("ffmpeg", HistoryStills::arguments(file, seconds));
}

double DesktopMedia::position() const {
    return player.loaded ? player.position : 0;
}

void DesktopMedia::refresh() {
    DesktopMediaState state;
    state.loaded = player.loaded;
    state.volume = player.volume();
    if (backend->showsArtwork()) {
        if (!state.loaded) requestArtwork({}, 0);
        // Wait for the duration, so a video's still never comes from before its tracks load.
        else if (player.duration > 0)
            requestArtwork(player.path(), player.hasVideo ? player.duration * .3 : 0);
    }
    if (state.loaded) {
        state.artwork = artwork;
        state.title = published.loaded ? published.title : QFileInfo(player.title).completeBaseName();
        state.position = position();
        state.duration = player.duration;
        state.rate = player.speed();
        state.video = player.hasVideo;
        state.paused = player.paused;
        state.previous = player.hasPrevious();
        state.next = player.hasNext();
    }
    state.resumable = !state.loaded && !player.continuation.isEmpty();
    if (state.resumable) {
        state.title = QFileInfo(player.continuation).completeBaseName();
        state.paused = state.video = true;
    }
    const bool seeked = clock.isValid() && state.loaded && published.jumped(state.position, clock.elapsed() / 1000.);
    if (clock.isValid() && state.sameMetadata(published) && !seeked) return;
    published = state;
    clock.start();
    backend->publish(state, seeked);
}

// Continues the last video as its card in History does.
void DesktopMedia::resume() {
    const QFileInfo file(player.continuation);
    // It may have gone since History last looked. Its card then says so, without an error.
    if (!file.isFile()) return player.history.recheck(file.absolutePath());
    player.open(file.filePath());
    if (window.isVisible()) bringForward(window);
}

void DesktopMedia::command(MediaCommand action, double value) {
    if (!published.accepts(action) || !std::isfinite(value)) return;
    switch (action) {
    case MediaCommand::Play:
    case MediaCommand::Pause:
    case MediaCommand::Toggle: published.resumable ? resume() : player.togglePause(); break;
    case MediaCommand::Previous: player.stepEpisode(-1); break;
    case MediaCommand::Next: player.stepEpisode(1); break;
    case MediaCommand::Seek: player.seek(value); break;
    case MediaCommand::Skip: player.skip(value); break;
    case MediaCommand::Volume: player.setVolume(qRound(qBound(0., value, 1.) * 100)); break;
    case MediaCommand::Rate: player.setSpeed(value); break;
    }
}
