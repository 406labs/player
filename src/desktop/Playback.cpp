#include "Playback.h"
#include "PlaybackErrors.h"
#include "History.h"
#include "TVmaze.h"
#include "Navigation.h"
#include "TrackPreferences.h"
#include <QDir>
#include <QFutureWatcher>
#include <QtConcurrentRun>
#include <algorithm>
#include <QFileDialog>
#include <QFileInfo>
#include <QSettings>
#include <cmath>

void PreviewImages::set(QImage image) {
    QMutexLocker lock(&mutex);
    current = std::move(image);
}
QImage PreviewImages::requestImage(const QString &, QSize *size, const QSize &) {
    QMutexLocker lock(&mutex);
    if (size) *size = current.size();
    return current;
}

Playback::Playback(PreviewImages *provider, History &recent, bool headless) : history(recent), images(provider) {
    client.reset(mpv_create());
    if (!client) qFatal("Cannot create libmpv");
    equalizer = std::make_unique<AudioEqualizer>(handle());
    // Integer output would clip a boost before mpv applies the volume.
    mpv_set_option_string(handle(), "audio-format", "float");
    for (const auto &[name, value] : {std::pair{"vo", "libmpv"}, {"hwdec", "auto-safe"},
            {"keep-open", "yes"}, {"load-scripts", "no"}, {"ytdl", "no"},
            {"config", "no"}, {"audio-display", "no"}, {"input-default-bindings", "no"},
            {"sub-auto", "fuzzy"}, {"video-timing-offset", "0"}})
        mpv_set_option_string(handle(), name, value);
    if (headless) mpv_set_option_string(handle(), "ao", "null");
    QSettings settings;
    // Keep the legacy (including imported Swift) preference as a read-only fallback.
    const auto shared = settings.value("completion", "ask");
    videoCompletion = settings.value("videoCompletion", shared).toString();
    audioCompletion = settings.value("audioCompletion", shared).toString();
    auto *checkpoint = new QTimer(this);
    checkpoint->setObjectName("progressCheckpoint");
    checkpoint->setInterval(15000);
    connect(checkpoint, &QTimer::timeout, this, [this] {
        if (loaded && !paused && !seekInProgress()) save();
    });
    // Match PlayerModel.lastSave. A deadline from the previous file can
    // erase a watched marker within the first frames of a replay.
    connect(this, &Playback::mediaReady, checkpoint, [checkpoint] { checkpoint->start(); });
    connect(this, &Playback::progressSaved, checkpoint, [checkpoint] { checkpoint->start(); });
    connect(this, &Playback::mediaChanging, checkpoint, &QTimer::stop);
    if (settings.value("playbackSettings/rememberVolume", true).toBool())
        level = qBound(0, settings.value("volume", 80).toInt(), 100);
    unmuted = level ? level : qBound(1, settings.value("unmuted", 80).toInt(), 100);
    mpv_set_option_string(handle(), "volume", QByteArray::number(level).constData());
    equalizer->setVolume(level);
    if (mpv_initialize(handle()) < 0) qFatal("Cannot initialize libmpv");
    seekTimeout.setSingleShot(true);
    seekTimeout.setInterval(3000);
    connect(&seekTimeout, &QTimer::timeout, this, [this] {
        // A paused decoder may never send another time-pos after an imprecise seek.
        double time = 0;
        if (!scrubbing && mpv_get_property(handle(), "time-pos", MPV_FORMAT_DOUBLE, &time) >= 0) {
            observePosition(time);
            emit changed();
        }
    });
    scrubTimer.setSingleShot(true);
    connect(&scrubTimer, &QTimer::timeout, this, &Playback::previewScrub);
    mpv_observe_property(handle(), 0, "time-pos", MPV_FORMAT_DOUBLE);
    mpv_observe_property(handle(), 0, "duration", MPV_FORMAT_DOUBLE);
    mpv_observe_property(handle(), 0, "video-out-params/aspect", MPV_FORMAT_DOUBLE);
    mpv_observe_property(handle(), 0, "pause", MPV_FORMAT_FLAG);
    mpv_observe_property(handle(), 0, "eof-reached", MPV_FORMAT_FLAG);
    mpv_observe_property(handle(), 0, "sub-visibility", MPV_FORMAT_FLAG);
    mpv_observe_property(handle(), 0, "track-list", MPV_FORMAT_NODE);
    mpv_observe_property(handle(), 0, "audio-delay", MPV_FORMAT_DOUBLE);
    mpv_observe_property(handle(), 0, "sub-delay", MPV_FORMAT_DOUBLE);
    mpv_set_wakeup_callback(handle(), [](void *ctx) {
        auto *self = static_cast<Playback *>(ctx);
        QMetaObject::invokeMethod(self, &Playback::drain, Qt::QueuedConnection);
    }, this);
    // A single decoder services both passes. While moving, only decode keyframes.
    refine.setSingleShot(true);
    refine.setInterval(140);
    connect(&refine, &QTimer::timeout, this, [this] {
        if (previewApproximate || previewUsec != desiredUsec) startPreview(false);
    });
    connect(&decoder, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        const auto data = decoder.readAllStandardOutput();
        if (desiredUsec < 0) return;
        if (decodingFile == file && status == QProcess::NormalExit && code == 0) {
            const QImage image = QImage::fromData(data);
            if (!image.isNull()) {
                if (!decodingDraft) thumbnails.insert(decodingUsec, new QImage(image));
                // Show intermediate frames during continuous motion. Never replace a cache hit
                // at the pointer with an older in-flight result.
                if (previewUsec != desiredUsec || previewApproximate)
                    showPreview(decodingUsec, image, decodingDraft);
            }
        }
        if (previewUsec == desiredUsec && !previewApproximate) return;
        if (decodingFile != file || decodingUsec != desiredUsec) startPreview(refine.isActive());
        else if (decodingDraft && !refine.isActive()) startPreview(false);
    });
}
Playback::~Playback() {
    mpv_set_wakeup_callback(handle(), nullptr, nullptr);
    decoder.disconnect(this);
    if (decoder.state() != QProcess::NotRunning) {
        decoder.kill();
        decoder.waitForFinished();
    }
}
void Playback::command(const QStringList &arguments) {
    QList<QByteArray> bytes;
    QList<const char *> args;
    for (const auto &argument : arguments) bytes.push_back(argument.toUtf8());
    for (const auto &value : bytes) args.push_back(value.constData());
    args.push_back(nullptr);
    const int result = mpv_command_async(handle(), 0, args.data());
    if (result < 0) fail(QString::fromUtf8(mpv_error_string(result)));
}
void Playback::fail(QString message) { error = std::move(message); emit changed(); }
void Playback::rendererReady(bool software) {
    emit rendererConfigured(software);
    if (ready) return;
    ready = true;
    if (!file.isEmpty()) load();
}
void Playback::chooseFile() {
    const QString path = QFileDialog::getOpenFileName(nullptr, tr("Open media"));
    if (!path.isEmpty()) open(path);
}
void Playback::chooseSubtitles() {
    const QString path = QFileDialog::getOpenFileName(nullptr, tr("Open subtitles"), {}, tr("Subtitles (*.srt *.ass *.ssa *.vtt *.sub)"));
    if (!path.isEmpty()) addSubtitles(path);
}
void Playback::openDroppedFile(const QUrl &url) {
    if (!url.isLocalFile()) return;
    const QString path = url.toLocalFile();
    const QFileInfo info(path);
    const QStringList subtitleTypes{"srt", "ass", "ssa", "vtt", "sub"};
    if (subtitleTypes.contains(info.suffix().toLower())) {
        addSubtitles(path);
        return;
    }
    open(path);
}
bool Playback::addSubtitles(const QString &path) {
    if (!loaded) { fail(tr("Open media before adding subtitles.")); return false; }
    const QFileInfo info(path);
    if (!info.isFile() || !info.isReadable()) { fail(tr("Cannot read %1").arg(path)); return false; }
    const QString canonical = info.canonicalFilePath();
    const auto name = canonical.toUtf8();
    const char *args[] = {"sub-add", name.constData(), "select", nullptr};
    if (mpv_command(handle(), args) < 0) { fail(tr("Cannot load subtitles from %1").arg(path)); return false; }
    mpv_set_property_string(handle(), "sub-visibility", "yes");
    refreshTracks();
    if (!record.externalSubtitles.contains(canonical)) record.externalSubtitles.append(canonical);
    record.subtitleKey = subtitleKey;
    for (const auto &entry : std::as_const(subtitleTracks))
        if (entry.toMap()["selected"].toBool()) TrackPreferences::remember(false, entry.toMap());
    save();
    return true;
}
void Playback::setVolume(int value) {
    value = qBound(0, value, 100);
    if (loaded) emit indicatorRequested(value ? "volume" : "muted",
        value ? tr("Volume %1%").arg(value) : tr("Muted"), value / 100.);
    if (level == value) return;
    level = value;
    if (level) unmuted = level;
    equalizer->setVolume(level);
    command({"set", "volume", QString::number(level)});
    QSettings settings;
    if (settings.value("playbackSettings/rememberVolume", true).toBool()) {
        settings.setValue("volume", level);
        settings.setValue("unmuted", unmuted);
    }
    emit volumeChanged();
}
void Playback::setDelay(bool audio, double seconds) {
    if (!loaded || !std::isfinite(seconds)) return;
    const auto &tracks = audio ? audioTracks : subtitleTracks;
    if (std::none_of(tracks.cbegin(), tracks.cend(), [](const QVariant &track) {
        return track.toMap()["selected"].toBool();
    })) {
        if (audio) emit indicatorRequested("audio", tr("No audio track selected"), -1);
        return;
    }
    const QString value = QString::number(seconds, 'f', 2);
    const auto &key = audio ? audioKey : subtitleKey;
    if (key.isEmpty()) return;
    const double previous = audioDelay;
    record.setDelay(audio, key, value.toDouble());
    applyTiming(audio, key);
    if (audio && audioDelay != previous) emit audioDelayEdited(previous);
    save();
    const QString signedValue = value.startsWith('-') ? value : "+" + value;
    emit indicatorRequested(audio ? "audio" : "cc",
        (audio ? tr("Audio %1 s") : tr("Subtitles %1 s")).arg(signedValue), -1);
}
void Playback::setRememberAspect(bool enabled) {
    if (rememberAspect == enabled) return;
    rememberAspect = enabled;
    if (enabled && loaded && hasVideo && aspectIndex) {
        record.aspectRatio = aspectRatios[aspectIndex];
        save();
    }
}
bool Playback::applyAspect(int index) {
    // Let mpv fit the picture before it draws subtitles. File-local options
    // automatically expire on replacement, including autoplay and audio files.
    const auto value = index ? aspectRatios[index].toLatin1() : QByteArray("no");
    const int result = mpv_set_property_string(handle(), "file-local-options/video-aspect-override", value.constData());
    if (result < 0) { fail(mpv_error_string(result)); return false; }
    // ASS normally inherits the video's pixel aspect. Keep glyphs square
    // during a correction, then restore the file's authored behavior.
    if (mpv_set_property_string(handle(), "file-local-options/sub-ass-video-aspect-override", index ? "1" : "no") < 0)
        mpv_set_property_string(handle(), "file-local-options/sub-ass-use-video-data", index ? "none" : "all");
    aspectIndex = index;
    return true;
}
void Playback::chooseAspect(int index) {
    if (!loaded || !hasVideo || index < 0 || index >= aspectRatios.size()) return;
    if (index != aspectIndex && !applyAspect(index)) return;
    if (rememberAspect) {
        record.aspectRatio = index ? aspectRatios[index] : QString();
        save();
    }
    emit changed();
    emit indicatorRequested("video", tr("Aspect ratio: %1").arg(aspectRatios[index]), -1);
}
void Playback::cycleTrack(bool audio) {
    if (!loaded) return;
    const auto &tracks = audio ? audioTracks : subtitleTracks;
    if (tracks.isEmpty()) {
        emit indicatorRequested(audio ? "audio" : "cc", audio ? tr("No audio tracks") : tr("No subtitle tracks"), -1);
        return;
    }
    int next = 0;
    if (audio || subtitles) {
        for (int i = 0; i < tracks.size(); ++i)
            if (tracks[i].toMap()["selected"].toBool()) next = i + 1;
    }
    if (next == tracks.size() && !audio) chooseTrack(false, 0);
    else chooseTrack(audio, tracks[next % tracks.size()].toMap()["trackId"].toInt());
}
void Playback::chooseTrack(bool audio, int id) {
    if (!loaded) return;
    const auto &tracks = audio ? audioTracks : subtitleTracks;
    int index = 0;
    while (index < tracks.size() && tracks[index].toMap()["trackId"].toInt() != id) ++index;
    if ((audio || id) && index == tracks.size()) return;
    const auto choice = id ? tracks.at(index).toMap() : QVariantMap{};
    if (!selectTrack(audio, id)) return;
    TrackPreferences::remember(audio, choice);
    if (audio) record.audioKey = audioKey;
    else record.subtitleKey = id ? subtitleKey : "off";
    save();
    const QString label = !id ? tr("Subtitles off") :
        (audio ? tr("Audio %1/%2 · %3") : tr("Subtitles %1/%2 · %3"))
            .arg(index + 1).arg(tracks.size()).arg(choice["label"].toString());
    emit indicatorRequested(audio ? "audio" : "cc", label, -1);
}
bool Playback::selectTrack(bool audio, int id) {
    const auto value = id ? QByteArray::number(id) : QByteArray("no");
    if (audio) equalizer->commit();
    if (mpv_set_property_string(handle(), audio ? "aid" : "sid", value.constData()) < 0) return false;
    if (!audio && id) mpv_set_property_string(handle(), "sub-visibility", "yes");
    refreshTracks();
    return true;
}
void Playback::restoreTracks() {
    for (const auto &external : record.externalSubtitles) {
        const QFileInfo info(external);
        if (!info.isAbsolute() || !info.isFile() || !info.isReadable()) continue;
        const auto path = external.toUtf8();
        const char *args[] = {"sub-add", path.constData(), "auto", nullptr};
        mpv_command(handle(), args);
    }
    refreshTracks();
    for (bool audio : {true, false}) {
        const auto &key = audio ? record.audioKey : record.subtitleKey;
        const int id = TrackPreferences::preferred(audio, audio ? audioTracks : subtitleTracks, key);
        if (id >= 0) selectTrack(audio, id);
    }
}
void Playback::applyTiming(bool audio, const QString &key) {
    double &delay = audio ? audioDelay : subtitleDelay;
    delay = key.isEmpty() ? 0 : record.delay(audio, key);
    mpv_set_property(handle(), audio ? "audio-delay" : "sub-delay", MPV_FORMAT_DOUBLE, &delay);
    if (!audio) {
        double rate = key.isEmpty() ? 1 : record.subtitleRate(key);
        mpv_set_property(handle(), "sub-speed", MPV_FORMAT_DOUBLE, &rate);
        emit subtitleTimingChanged();
    }
    emit changed();
}
void Playback::refreshTracks() {
    // A queued notification may describe a previous selection. Read the current list.
    mpv_node tracks{};
    if (mpv_get_property(handle(), "track-list", MPV_FORMAT_NODE, &tracks) < 0) return;
    readTracks(tracks);
    mpv_free_node_contents(&tracks);
}
void Playback::readTracks(const mpv_node &tracks) {
    QString audio, subtitle;
    bool embeddedCover = false;
    bool renderedSelected = false;
    hasVideo = false;
    audioTracks.clear();
    subtitleTracks.clear();
    if (tracks.format == MPV_FORMAT_NODE_ARRAY) {
        for (int i = 0; i < tracks.u.list->num; ++i) {
            const auto &track = tracks.u.list->values[i];
            if (track.format != MPV_FORMAT_NODE_MAP) continue;
            QString type, name, language, codec, external;
            int id = 0, stream = -1;
            bool selected = false, albumArt = false;
            QVariantMap metadata;
            const auto &fields = *track.u.list;
            for (int j = 0; j < fields.num; ++j) {
                const QByteArray key(fields.keys[j]);
                const auto &v = fields.values[j];
                if (key == "id" && v.format == MPV_FORMAT_INT64) id = int(v.u.int64);
                if (key == "ff-index" && v.format == MPV_FORMAT_INT64) stream = int(v.u.int64);
                if (key == "albumart" && v.format == MPV_FORMAT_FLAG) albumArt = v.u.flag;
                if (key == "selected" && v.format == MPV_FORMAT_FLAG) selected = v.u.flag;
                if (v.format == MPV_FORMAT_FLAG && (key == "forced" || key == "default" ||
                    key == "hearing-impaired" || key == "visual-impaired" || key == "commentary"))
                    metadata.insert(QString::fromLatin1(key), bool(v.u.flag));
                if (v.format != MPV_FORMAT_STRING) continue;
                if (key == "type") type = QString::fromUtf8(v.u.string);
                if (key == "codec") codec = QString::fromUtf8(v.u.string);
                if (key == "external-filename") external = QString::fromUtf8(v.u.string);
                if (key == "title") name = QString::fromUtf8(v.u.string);
                if (key == "lang") language = QString::fromUtf8(v.u.string);
            }
            if (type == "video" && !albumArt) hasVideo = true;
            if (type == "video" && albumArt && external.isEmpty()) embeddedCover = true;
            if (type != "audio" && type != "sub") continue;
            // A retimed track replaces the rendered cues, never the user's selection.
            if (type == "sub" && id == renderedSubtitleId) {
                renderedSelected = selected;
                continue;
            }
            const auto key = PlaybackStore::trackKey(type == "audio", id, stream, codec, name, language, external);
            if (selected) (type == "audio" ? audio : subtitle) = key;
            metadata.insert("stream", stream);
            metadata.insert("external", external);
            metadata.insert("codec", codec);
            metadata.insert("title", name);
            metadata.insert("lang", language);
            if (name.isEmpty()) name = tr("Track %1").arg(id);
            if (!language.isEmpty()) name += " · " + language;
            auto &list = type == "audio" ? audioTracks : subtitleTracks;
            metadata.insert("trackId", id);
            metadata.insert("key", key);
            metadata.insert("label", name);
            metadata.insert("selected", selected);
            list.append(metadata);
        }
    }
    if (renderedSelected) {
        subtitle = subtitleKey;
        for (auto &row : subtitleTracks) {
            auto fields = row.toMap();
            fields["selected"] = fields.value("key").toString() == subtitle;
            row = fields;
        }
    }
    audioCover = embeddedCover && !hasVideo ? HistoryStills::url(file, 0) : QString();
    if (audio != audioKey) applyTiming(true, audioKey = audio);
    if (subtitle != subtitleKey) applyTiming(false, subtitleKey = subtitle);
    emit tracksChanged();
}
void Playback::attachTVmaze(TVmaze &service) {
    ordering = &service;
    connect(&service, &TVmaze::settingsChanged, this, [this] {
        if (loaded) ordering->prepareOrder(file);
        updateOrder();
    });
    connect(&service, &TVmaze::changed, this, &Playback::updateOrder);
    connect(this, &Playback::mediaReady, this, [this] { ordering->prepareOrder(file); });
}

void Playback::updateOrder() {
    auto adjacent = [this](int direction) {
        if (episode < 0) return -1;
        const int result = ordering ? ordering->adjacent(file, episodes, direction) : episode + direction;
        return result >= 0 && result < episodes.size() && result != episode ? result : -1;
    };
    int before = adjacent(-1), after = adjacent(1);
    if (before != previousIndex || after != nextIndex) {
        previousIndex = before;
        nextIndex = after;
        emit folderChanged();
    }
}

void Playback::scanFolder(int direction) {
    const QFileInfo current(file);
    const unsigned request = ++scanId;
    auto *scan = new QFutureWatcher<QStringList>(this);
    connect(scan, &QFutureWatcherBase::finished, this, [this, current, scan, request, direction] {
        scan->deleteLater();
        if (request != scanId || file != current.filePath()) return;
        episodes = scan->result();
        episode = episodes.indexOf(current.fileName());
        updateOrder();
        emit folderChanged();
        if (direction) { openAdjacent(direction); return; }
        if (!completed || clipEditing || episode < 0) return;
        // Manual navigation spans the folder. Autoplay follows the same media groups as History.
        const auto candidates = history.playbackFiles(current, episodes, !hasVideo);
        const int next = hasVideo && ordering ? ordering->adjacent(file, candidates, 1)
                                              : candidates.indexOf(current.fileName()) + 1;
        if (next < 0 || next >= candidates.size()) return;
        if (completionPolicy() == "always") open(current.dir().filePath(candidates.at(next)));
        else if (completionPolicy() == "ask") {
            nextFile = candidates.at(next);
            emit completionChanged();
        }
    });
    scan->setFuture(QtConcurrent::run([current] {
        auto files = History::folderFiles(current.dir());
        if (!files.contains(current.fileName())) files.prepend(current.fileName());
        return files;
    }));
}
void Playback::openEpisode(int index) {
    if (index >= 0 && index < episodes.size() && index != episode)
        open(QFileInfo(file).dir().filePath(episodes.at(index)));
}
void Playback::stepEpisode(int direction) {
    if (!loaded || (direction != -1 && direction != 1)) return;
    scanFolder(direction);
}
void Playback::openAdjacent(int direction) {
    const int index = direction < 0 ? previousIndex : nextIndex;
    const QString icon = direction > 0 ? "next" : "previous";
    if (index < 0 || index >= episodes.size()) {
        emit indicatorRequested(icon, direction > 0 ? tr("Last file in this folder") : tr("First file in this folder"), -1);
        return;
    }
    const QString name = episodes.at(index);
    const QString message = tr("%1/%2 · %3").arg(index + 1).arg(episodes.size()).arg(name);
    openEpisode(index);
    if (title == name) emit indicatorRequested(icon, message, -1);
}
void Playback::toggleSubtitles() { command({"cycle", "sub-visibility"}); }
void Playback::stepFrame(bool back) {
    if (!back) {
        backstepAfterRestart = false;
        command({"frame-step"});
        return;
    }
    if (backstepAfterRestart) return;
    // VideoToolbox can take hundreds of milliseconds to decode a long GOP
    // on every backstep. Keep mpv's exact previous-frame operation, but use
    // the software decoder for this paused inspection session.
    if (savedDecoder.isEmpty()) {
        char *active = mpv_get_property_string(handle(), "hwdec-current");
        const bool videoToolbox = active && QByteArray(active).startsWith("videotoolbox");
        mpv_free(active);
        if (videoToolbox) {
            char *mode = mpv_get_property_string(handle(), "hwdec");
            if (mode && *mode && mpv_set_property_string(handle(), "hwdec", "no") >= 0) {
                savedDecoder = mode;
                // The decoder change seeks back to the current frame. mpv can
                // accept a backstep during that seek and silently discard it.
                backstepAfterRestart = true;
            }
            mpv_free(mode);
        }
    }
    if (!backstepAfterRestart) command({"frame-back-step"});
}
void Playback::restoreDecoder() {
    backstepAfterRestart = false;
    if (savedDecoder.isEmpty()) return;
    if (mpv_set_property_string(handle(), "hwdec", savedDecoder.constData()) >= 0)
        savedDecoder.clear();
}
void Playback::togglePause() {
    if (!loaded || scrubbing || holding) return;
    // Read the engine directly so two presses before the next property notification
    // still toggle twice. Automatic pauses (including EOF) never enter this path.
    int current = 0, eof = 0;
    if (mpv_get_property(handle(), "pause", MPV_FORMAT_FLAG, &current) < 0) return;
    if (current) restoreDecoder();
    if (mpv_get_property(handle(), "eof-reached", MPV_FORMAT_FLAG, &eof) >= 0 && eof) {
        seekTo(0, false, false);
        current = 1;
    }
    int next = !current;
    const int result = mpv_set_property(handle(), "pause", MPV_FORMAT_FLAG, &next);
    if (result < 0) { fail(mpv_error_string(result)); return; }
    paused = next;
    if (paused) {
        double time = 0;
        if (mpv_get_property(handle(), "time-pos", MPV_FORMAT_DOUBLE, &time) >= 0) observePosition(time);
        save();
    }
    emit changed();
    emit indicatorRequested(paused ? "pause" : "play", paused ? tr("Paused") : tr("Playing"), -1);
}
void Playback::seek(double seconds) {
    seekTo(seconds, seconds >= position);
}
void Playback::skip(double seconds) {
    if (seconds != 0) seekTo(position + seconds, seconds > 0);
}
void Playback::seekTo(double seconds, bool forward, bool feedback) {
    if (!loaded || !std::isfinite(seconds) || duration <= 0) return;
    backstepAfterRestart = false;
    clearCompletion();
    const double target = qBound(0., seconds, duration);
    if (!seekTimeout.isActive() || seekTarget != target) {
        const auto time = QByteArray::number(target, 'g', 15);
        equalizer->commit();
        const char *args[] = {"seek", time.constData(), "absolute+exact", nullptr};
        const int result = mpv_command(handle(), args);
        if (result < 0) { fail(mpv_error_string(result)); return; }
        seekTarget = target;
        seekTimeout.start();
    }
    // Further skips in the same event turn accumulate from the requested time.
    position = target;
    emit changed();
    if (feedback) emit seekRequested(target, forward);
}
void Playback::observePosition(double seconds) {
    if (scrubbing) return;
    if (seekTimeout.isActive()) {
        int seeking = 0;
        if (std::abs(seconds - seekTarget) > .5 ||
            (mpv_get_property(handle(), "seeking", MPV_FORMAT_FLAG, &seeking) >= 0 && seeking)) return;
        seekTimeout.stop();
    }
    position = seconds;
}
void Playback::cancelScrubAndSeek() {
    seekTimeout.stop();
    scrubTimer.stop();
    scrubbing = false;
}
void Playback::beginScrub() {
    if (!loaded || scrubbing) return;
    backstepAfterRestart = false;
    int current = 0, hold = 1;
    if (mpv_get_property(handle(), "pause", MPV_FORMAT_FLAG, &current) < 0 ||
        mpv_set_property(handle(), "pause", MPV_FORMAT_FLAG, &hold) < 0) return;
    clearCompletion();
    resumeAfterScrub = !current;
    paused = scrubbing = true;
    scrubForward = true;
    lastScrubSeek.invalidate();
    emit changed();
}
void Playback::scrub(double seconds) {
    if (!std::isfinite(seconds)) return;
    if (!scrubbing) { seek(seconds); save(); return; }
    const double target = qBound(0., seconds, duration);
    if (target != position) scrubForward = target > position;
    position = target;
    // The first move is immediate. Subsequent moves replace the pending position.
    if (!scrubTimer.isActive()) {
        const auto delay = lastScrubSeek.isValid() ? 80 - lastScrubSeek.elapsed() : 0;
        if (delay <= 0) { previewScrub(); return; }
        scrubTimer.start(int(delay));
    }
    emit changed();
}
void Playback::previewScrub() {
    seekTo(position, scrubForward, false);
    lastScrubSeek.start();
}
void Playback::endScrub() {
    if (!scrubbing) return;
    scrubTimer.stop();
    scrubbing = false;
    seekTo(position, scrubForward);
    int hold = !resumeAfterScrub;
    const int result = mpv_set_property(handle(), "pause", MPV_FORMAT_FLAG, &hold);
    if (result < 0) { fail(mpv_error_string(result)); return; }
    paused = hold;
    save();
    emit changed();
}
void Playback::holdFrame() {
    if (!loaded || scrubbing || holding) return;
    int current = 0, hold = 1;
    if (mpv_get_property(handle(), "pause", MPV_FORMAT_FLAG, &current) < 0 ||
        mpv_set_property(handle(), "pause", MPV_FORMAT_FLAG, &hold) < 0) return;
    resumeAfterHold = !current;
    paused = holding = true;
    emit changed();
}
void Playback::releaseFrame() {
    if (!holding) return;
    holding = false;
    // Opening the clip editor pauses playback and closes the panel mid-drag.
    int hold = !resumeAfterHold || clipEditing;
    const int result = mpv_set_property(handle(), "pause", MPV_FORMAT_FLAG, &hold);
    if (result < 0) { fail(mpv_error_string(result)); return; }
    paused = hold;
    emit changed();
}
void Playback::resetMedia() {
    save();
    restoreDecoder();
    holding = false;
    emit mediaChanging();
    equalizer->end();
    cancelScrubAndSeek();
    clearCompletion();
    clearPreview();
    thumbnails.clear();
    ++scanId;
    loaded = hasVideo = paused = false;
    videoAspect = 0;
    aspectIndex = 0;
    subtitles = true;
    position = duration = audioDelay = subtitleDelay = 0;
    file.clear();
    title.clear();
    audioTitle.clear();
    audioArtist.clear();
    audioCover.clear();
    error.clear();
    record = {};
    audioKey.clear();
    subtitleKey.clear();
    renderedSubtitleId = -1;
    audioTracks.clear();
    subtitleTracks.clear();
    requestedStart = -1;
    episode = previousIndex = nextIndex = -1;
    episodes.clear();
    emit tracksChanged();
    emit folderChanged();
}
void Playback::reveal() {
    if (loaded && !history.reveal(QFileInfo(file).absolutePath())) fail(tr("Cannot open this folder."));
}
void Playback::showHistory() {
    resetMedia();
    command({"stop"});
    emit restoreWindow();
    history.refresh();
    emit changed();
}
void Playback::open(const QString &path) { openAt(path, -1); }
void Playback::openAt(const QString &path, double seconds) {
    const QFileInfo info(path);
    if (!info.isFile() || !info.isReadable() || !History::supportsMedia(info)) {
        fail(tr("Cannot open %1").arg(path));
        return;
    }
    resetMedia();
    requestedStart = std::isfinite(seconds) ? seconds : -1;
    file = info.canonicalFilePath();
    title = info.fileName();
    record = store.load(file);
    scanFolder();
    emit changed();
    if (ready) load();
}
void Playback::load() {
    // Hold the new file until its selected tracks, timing and start time are restored.
    command({"loadfile", file, "replace", "-1",
             "pause=yes,aid=auto,sid=auto,sub-visibility=yes,audio-delay=0,sub-delay=0,sub-speed=1,af="});
}
void Playback::fileLoaded() {
    char *path = mpv_get_property_string(handle(), "path");
    const bool current = path && !file.isEmpty() && QFileInfo(QString::fromUtf8(path)).canonicalFilePath() == file;
    mpv_free(path);
    if (!current || loaded) return;
    loaded = true;
    mpv_get_property(handle(), "duration", MPV_FORMAT_DOUBLE, &duration);
    mpv_get_property(handle(), "video-out-params/aspect", MPV_FORMAT_DOUBLE, &videoAspect);
    demuxerStart = 0;
    mpv_get_property(handle(), "demuxer-start-time", MPV_FORMAT_DOUBLE, &demuxerStart);
    restoreTracks();
    if (hasVideo && rememberAspect) {
        const int index = aspectRatios.indexOf(record.aspectRatio);
        if (index > 0) applyAspect(index);
    }
    const bool equalized = equalizer->begin(!hasVideo);
    if (!hasVideo) {
        // File tags are distinct from stream names and the filename used for navigation.
        auto tag = [this](const char *key) {
            char *value = mpv_get_property_string(handle(), key);
            const auto text = QString::fromUtf8(value).simplified();
            mpv_free(value);
            return text;
        };
        audioTitle = tag("metadata/by-key/title");
        if (audioTitle.isEmpty()) audioTitle = QFileInfo(title).completeBaseName();
        audioArtist = tag("metadata/by-key/artist");
    }
    const double start = record.resumePosition();
    if (requestedStart >= 0) seekTo(requestedStart, false, false);
    else if (start > 0 && duration - start > 5) seekTo(start, false, false);
    // Replace the audio mpv buffered before the equalizer was added.
    else if (equalized) seekTo(0, false, false);
    emit mediaReady();
    history.opened(file, duration, record.bookmarks.size(), navigation.chapterTitle(record.position),
                   !hasVideo, audioTitle, audioArtist);
    mpv_set_property_string(handle(), "pause", "no");
    paused = false;
    emit changed();
}
void Playback::save() {
    if (!loaded) return;
    record.updateProgress(position, duration);
    if (!store.save(file, record)) fail(tr("Could not save playback progress."));
    emit progressSaved(file, record.percent());
    history.updateProgress(file, record.position, record.duration > 0 ? record.duration : duration,
                           record.bookmarks.size(), navigation.chapterTitle(record.position));
}
void Playback::setPolicy(bool audio, const QString &value) {
    if (value != "ask" && value != "always" && value != "history" && value != "never") return;
    (audio ? audioCompletion : videoCompletion) = value;
    QSettings().setValue(audio ? "audioCompletion" : "videoCompletion", value);
    emit policyChanged();
}
void Playback::clearCompletion() {
    completed = false;
    if (nextFile.isEmpty()) return;
    nextFile.clear();
    emit completionChanged();
}
void Playback::finishPlayback() {
    if (!loaded || completed || scrubbing || (seekInProgress() && position < duration - .05)) return;
    int eof = 0;
    if (mpv_get_property(handle(), "eof-reached", MPV_FORMAT_FLAG, &eof) < 0 || !eof) return;
    cancelScrubAndSeek();
    completed = paused = true;
    position = duration;
    mpv_set_property_string(handle(), "pause", "yes");
    save();
    if (clipEditing) return;
    if (completionPolicy() == "history") showHistory();
    else if (completionPolicy() != "never") scanFolder();
}
void Playback::respondToNext(bool playNext, bool remember) {
    if (!completed || nextFile.isEmpty()) return;
    const auto path = QFileInfo(file).dir().filePath(nextFile);
    clearCompletion();
    if (remember) setPolicy(!hasVideo, playNext ? "always" : "history");
    if (playNext) open(path);
    else showHistory();
}
void Playback::drain() {
    bool dirty = false;
    for (;;) {
        mpv_event *event = mpv_wait_event(handle(), 0);
        if (event->event_id == MPV_EVENT_NONE) break;
        if (event->event_id == MPV_EVENT_PLAYBACK_RESTART && backstepAfterRestart) {
            int seeking = 0;
            if (mpv_get_property(handle(), "seeking", MPV_FORMAT_FLAG, &seeking) >= 0 && !seeking) {
                backstepAfterRestart = false;
                if (loaded && paused) command({"frame-back-step"});
            }
        }
        if (event->event_id == MPV_EVENT_AUDIO_RECONFIG) equalizer->outputChanged();
        if (event->event_id == MPV_EVENT_FILE_LOADED) {
            fileLoaded();
        } else if (event->event_id == MPV_EVENT_END_FILE) {
            auto *end = static_cast<mpv_event_end_file *>(event->data);
            if (end->reason == MPV_END_FILE_REASON_ERROR) {
                const auto name = QFileInfo(file).fileName();
                showHistory();
                fail(playbackFailure(end->error, name));
            }
        } else if (event->event_id == MPV_EVENT_COMMAND_REPLY && event->error < 0) {
            fail(mpv_error_string(event->error));
        } else if (loaded && event->event_id == MPV_EVENT_PROPERTY_CHANGE) {
            auto *p = static_cast<mpv_event_property *>(event->data);
            if (!p->data) continue;
            const QByteArray name(p->name);
            if (name == "track-list") {
                refreshTracks();
                continue;
            }
            if (name == "eof-reached" && *static_cast<int *>(p->data)) finishPlayback();
            if (name == "audio-delay") audioDelay = *static_cast<double *>(p->data);
            if (name == "sub-delay" && renderedSubtitleId < 0) subtitleDelay = *static_cast<double *>(p->data);
            if (name == "time-pos" && !completed) {
                const bool settling = seekInProgress();
                observePosition(*static_cast<double *>(p->data));
                if (settling && !seekInProgress() && paused) save();
            }
            if (name == "duration") duration = *static_cast<double *>(p->data);
            if (name == "video-out-params/aspect") {
                videoAspect = *static_cast<double *>(p->data);
                emit videoAspectChanged();
            }
            if (name == "pause") paused = completed || scrubbing || *static_cast<int *>(p->data);
            if (name == "sub-visibility") subtitles = *static_cast<int *>(p->data);
            dirty = true;
        }
    }
    if (dirty) emit changed();
}
void Playback::requestPreview(double seconds) {
    if (!loaded || !hasVideo || duration <= 0 || !std::isfinite(seconds)) return;
    const qint64 next = qRound64(qBound(0., seconds, duration) * 1000000.);
    if (next == desiredUsec && (next == previewUsec || decoder.state() != QProcess::NotRunning)) return;
    desiredUsec = next;
    if (const auto *hit = thumbnails.object(next)) {
        refine.stop();
        showPreview(next, *hit);
    } else {
        refine.start();
        startPreview(true);
    }
}
void Playback::showPreview(qint64 usec, const QImage &image, bool draft) {
    if (usec == previewUsec && draft == previewApproximate) return;
    previewApproximate = draft;
    images->set(image);
    previewUsec = usec;
    preview = QString("image://frames/%1").arg(++revision);
    emit previewChanged();
}
void Playback::clearPreview() {
    refine.stop();
    previewApproximate = false;
    desiredUsec = -1;
    decodingFile.clear();
    if (decoder.state() != QProcess::NotRunning) decoder.kill();
    previewUsec = -1;
    preview.clear();
    emit previewChanged();
}
void Playback::startPreview(bool draft) {
    if (desiredUsec < 0 || decoder.state() != QProcess::NotRunning) return;
    decodingUsec = desiredUsec;
    decodingFile = file;
    decodingDraft = draft;
    // mpv's exact seek accepts a frame up to 5 ms before the target. Seek
    // to the preceding keyframe and trim against that same timestamp. Pad
    // the final frame so the right edge still has a picture to select.
    // Use mpv's time origin. FFmpeg may otherwise count AAC priming samples
    // before the first video frame as part of the seek offset.
    const double start = demuxerStart + qMax<qint64>(0, desiredUsec - 5000) / 1000000.;
    QStringList args{"-nostdin", "-loglevel", "error", "-threads", "1", "-filter_threads", "1",
                     "-seek_timestamp", "1", "-ss", QString::number(start, 'f', 6), "-noaccurate_seek"};
    if (draft) args << "-skip_frame" << "nokey";
    args << "-i" << file << "-frames:v" << "1" << "-an" << "-sn" << "-vf"
         << (draft ? "scale=128:72:force_original_aspect_ratio=decrease"
                   : "tpad=stop_mode=clone:stop=1,trim=start=0,scale=384:216:force_original_aspect_ratio=decrease")
         << "-fps_mode" << "passthrough"
         << "-f" << "image2pipe" << "-c:v" << "mjpeg" << "-threads" << "1" << "pipe:1";
    decoder.start("ffmpeg", args);
}
