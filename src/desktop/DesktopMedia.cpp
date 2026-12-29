#include "DesktopMedia.h"
#include "History.h"
#include "Playback.h"
#include <QFileInfo>
#include <QWindow>
#include <utility>

void bringForward(QWindow &window) {
    if (!window.isVisible()) return;
    if (window.windowStates().testFlag(Qt::WindowMinimized)) window.showNormal();
    window.raise();
    window.requestActivate();
}

void DesktopMediaBackend::bringForward(QWindow &window) { ::bringForward(window); }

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
    for (auto signal : {&Playback::changed, &Playback::continuationChanged, &Playback::volumeChanged, &Playback::speedChanged})
        connect(&player, signal, this, &DesktopMedia::refresh);
    // A closing file loses its tracks and folder before History is back with the last video. The change
    // that follows covers them, so the system never hears that there's nothing to play.
    for (auto signal : {&Playback::tracksChanged, &Playback::folderChanged})
        connect(&player, signal, this, [this] { if (this->player.loaded) refresh(); });
    // The window comes to the front once the file has loaded and has a picture. A file that fails to load,
    // or that another one replaces, no longer counts.
    connect(&player, &Playback::mediaChanging, this, [this] {
        showWhenLoaded = false;
        awaited.clear();
    });
    connect(&player, &Playback::mediaReady, this, [this] {
        if (this->player.loaded && std::exchange(showWhenLoaded, false) && this->player.hasVideo) backend->bringForward(this->window);
    }, Qt::QueuedConnection);
    // The cards hear of a change first.
    connect(&player.history, &History::changed, this, &DesktopMedia::historyChanged, Qt::QueuedConnection);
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

DesktopMediaState DesktopMedia::last() const {
    DesktopMediaState state;
    // A card knows whether its next file follows, but only while History shows.
    state.path = player.continuation.isEmpty() ? player.history.lastVideo()["path"].toString() : player.continuation;
    state.title = QFileInfo(state.path).completeBaseName();
    state.resumable = !state.path.isEmpty();
    state.paused = state.video = true;
    const auto entry = player.history.entry(state.path);
    PlaybackRecord record;
    record.position = entry["position"].toDouble();
    record.duration = entry["duration"].toDouble();
    state.position = record.resumePosition();
    state.duration = record.duration;
    return state;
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
        state.path = published.loaded ? published.path : player.path();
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
        state.path = player.continuation;
        state.title = QFileInfo(state.path).completeBaseName();
        state.paused = state.video = true;
    }
    state.continues = player.keyContinues;
    if (state.continues) state.lastVideo = last().title;
    const bool seeked = clock.isValid() && state.loaded && published.jumped(state.position, clock.elapsed() / 1000.);
    if (clock.isValid() && state.sameMetadata(published) && !seeked) return;
    published = state;
    clock.start();
    backend->publish(state, seeked);
}

// Continues the last video as its card in History does.
void DesktopMedia::resume() {
    // Another file is opening.
    if (!player.path().isEmpty()) return;
    const QFileInfo file(player.continuation);
    // Its card can't continue yet either, and may continue with another file in a moment.
    if (player.history.loading(file.absolutePath())) return;
    // It may have gone since History last looked. Its card then says so, without an error.
    if (!file.isFile()) return player.history.recheck(file.absolutePath());
    player.open(file.filePath());
    showWhenLoaded = !player.path().isEmpty();
}

void DesktopMedia::continueLast() {
    if (!player.path().isEmpty()) return;
    awaited = player.history.lastVideo();
    historyChanged();
}

void DesktopMedia::historyChanged() {
    if (player.keyContinues) refresh();
    if (awaited.isEmpty()) return;
    // The key was for this entry. Without it, another video would be the last one. A drive that comes back
    // at another mount point changes the entry's path, but not its name and date.
    const auto last = player.history.lastVideo();
    const QFileInfo file(last["path"].toString());
    const bool same = last["date"] == awaited["date"] && file.fileName() == QFileInfo(awaited["path"].toString()).fileName();
    if (same && player.history.loading(file.absolutePath())) return;
    awaited.clear();
    // Its file or drive can be gone. Player then stays on History, where the card says so.
    if (same && !player.continuation.isEmpty()) resume();
}

// With the setting on, a paused video that the key starts is shown too. Pausing one, or playing music, isn't
// a reason to leave another app. Picture in picture is always in front already, unless it's minimized.
void DesktopMedia::toggle() {
    const bool paused = player.paused;
    player.togglePause();
    const bool inFront = window.flags().testFlag(Qt::WindowStaysOnTopHint) && !window.windowStates().testFlag(Qt::WindowMinimized);
    if (paused && !player.paused && player.hasVideo && player.keyContinues && !inFront) backend->bringForward(window);
}

void DesktopMedia::command(MediaCommand action, double value) {
    if (!published.accepts(action) || !std::isfinite(value)) return;
    switch (action) {
    case MediaCommand::Play:
    case MediaCommand::Pause:
    case MediaCommand::Toggle: published.resumable ? resume() : toggle(); break;
    case MediaCommand::Previous: player.stepEpisode(-1); break;
    case MediaCommand::Next: player.stepEpisode(1); break;
    case MediaCommand::Seek: player.seek(value); break;
    case MediaCommand::Skip: player.skip(value); break;
    case MediaCommand::Volume: player.setVolume(qRound(qBound(0., value, 1.) * 100)); break;
    case MediaCommand::Rate: player.setSpeed(value); break;
    }
}
