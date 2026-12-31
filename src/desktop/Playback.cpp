#include "Playback.h"
#include "PlaybackErrors.h"
#include "AudioDecoder.h"
#include "Crossfade.h"
#include "History.h"
#include "MediaExtraction.h"
#include "MediaTypes.h"
#include "TVmaze.h"
#include "Navigation.h"
#include "TrackPreferences.h"
#include <QDeadlineTimer>
#include <QCoreApplication>
#include <QDir>
#include <algorithm>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QSettings>
#include <cmath>
#include <utility>

void PreviewImages::set(QImage image) {
    QMutexLocker lock(&mutex);
    current = std::move(image);
}
QImage PreviewImages::requestImage(const QString &, QSize *size, const QSize &) {
    QMutexLocker lock(&mutex);
    if (size) *size = current.size();
    return current;
}

static constexpr uint64_t editReply = 1;
static constexpr uint64_t screenshotReply = 2;
static constexpr uint64_t devicesReply = 3;
static constexpr uint64_t outputReply = 4;
static constexpr uint64_t decoderReply = 5;
static constexpr uint64_t pauseReply = 6;
static constexpr uint64_t filterReply = 7;
static constexpr uint64_t backstepReply = 8;
static constexpr uint64_t endReply = 9;
static constexpr uint64_t cacheReply = 15;
static constexpr uint64_t holdReply = 16;
static constexpr uint64_t texturesReply = 13;
static constexpr uint64_t pauseChangedReply = 14;
static constexpr uint64_t textScaleReply = 17;
// The number of the read follows in the higher bits. Playback.h has 19.
static constexpr uint64_t trackListReply = 18;
// The number of the seek follows in the higher bits.
static constexpr uint64_t seekReply = 10, positionReply = 11, endedReply = 12;
// The equalizer's own requests have 13.
static constexpr int seekShift = 8;

// The names of the codecs mpv can decode. They come with its FFmpeg, so one player speaks for all.
static const QSet<QString> &decoders(mpv_handle *mpv) {
    static const auto codecs = [mpv] {
        QSet<QString> names;
        mpv_node list{};
        if (mpv_get_property(mpv, "decoder-list", MPV_FORMAT_NODE, &list) < 0) return names;
        for (int i = 0; list.format == MPV_FORMAT_NODE_ARRAY && i < list.u.list->num; ++i) {
            const auto &decoder = list.u.list->values[i];
            for (int j = 0; decoder.format == MPV_FORMAT_NODE_MAP && j < decoder.u.list->num; ++j)
                if (qstrcmp(decoder.u.list->keys[j], "codec") == 0 && decoder.u.list->values[j].format == MPV_FORMAT_STRING)
                    names.insert(QString::fromUtf8(decoder.u.list->values[j].u.string));
        }
        mpv_free_node_contents(&list);
        return names;
    }();
    return codecs;
}
static QVariantList decodable(const QVariantList &tracks) {
    QVariantList playable;
    for (const auto &track : tracks)
        if (track.toMap()["decodable"].toBool()) playable.append(track);
    return playable;
}
static int selectedTrack(const QVariantList &tracks) {
    for (const auto &track : tracks)
        if (track.toMap()["selected"].toBool()) return track.toMap()["trackId"].toInt();
    return -1;
}

static QString subtitleFallback() {
#ifdef Q_OS_MACOS
    // CoreText can return a PingFang face that bundled libass cannot open.
    return QStringLiteral("/System/Library/Fonts/Hiragino Sans GB.ttc");
#elif defined(Q_OS_LINUX)
    // Linux packages may run on a host with no CJK fonts in fontconfig.
    return QDir(QCoreApplication::applicationDirPath()).filePath("../share/player/NotoSansCJK-Regular.ttc");
#else
    return {};
#endif
}

Playback::Deck *Playback::addDeck() {
    const bool first = decks.empty();
    auto &deck = *decks.emplace_back(std::make_unique<Deck>());
    auto *mpv = deck.client.get();
    if (!mpv) { decks.pop_back(); return nullptr; }
    deck.equalizer = std::make_unique<AudioEqualizer>(mpv);
    // Integer output would clip a boost before mpv applies the volume.
    mpv_set_option_string(mpv, "audio-format", "float");
    for (const auto &[name, value] : {std::pair{"vo", first ? "libmpv" : "null"}, {"hwdec", "auto-safe"},
            {"keep-open", "yes"}, {"load-scripts", "no"}, {"ytdl", "no"},
            {"config", "no"}, {"audio-display", "no"}, {"input-default-bindings", "no"},
            {"sub-auto", "fuzzy"}, {"video-timing-offset", "0"},
            // Without this mpv drops the audio track when no sound output opens.
            {"audio-fallback-to-null", "yes"},
            {"screenshot-format", "png"}, {"screenshot-template", "%F - %wH-%wM-%wS.%wT - %n"}})
        mpv_set_option_string(mpv, name, value);
    if (first) {
        // mpv passes subfont.ttf to libass as a last resort after the chosen
        // font and system fallback. Limit config discovery to our own link.
        const auto font = subtitleFallback();
        if (!font.isEmpty() && QFileInfo(font).isReadable()) {
            auto &dir = subtitleConfig.emplace();
            if (dir.isValid() && QFile::link(font, dir.filePath("subfont.ttf")) &&
                mpv_set_option_string(mpv, "config-dir", dir.path().toUtf8().constData()) >= 0)
                mpv_set_option_string(mpv, "config", "yes");
        }
    }
    if (headless) mpv_set_option_string(mpv, "ao", "null");
    mpv_set_option_string(mpv, "volume", QByteArray::number(level).constData());
    mpv_set_option_string(mpv, "speed", QByteArray::number(speed()).constData());
    deck.equalizer->setVolume(level);
    deck.equalizer->setSound(sound);
    if (mpv_initialize(mpv) < 0) { decks.pop_back(); return nullptr; }
    deck.files = DriveStream::attach(mpv);
    deck.requests = std::make_unique<HeldRequests>(mpv);
    deck.reader.reset(mpv_create_weak_client(mpv, "reader"));
    // It only wants answers. Events nobody takes would fill its queue.
    for (int event = MPV_EVENT_START_FILE; deck.reader && event <= MPV_EVENT_HOOK; ++event)
        mpv_request_event(deck.reader.get(), mpv_event_id(event), 0);
    // Read the list now, since a call can wait for the picture once a file plays.
    decoders(mpv);
    mpv_observe_property(mpv, 0, "time-pos", MPV_FORMAT_DOUBLE);
    mpv_observe_property(mpv, 0, "duration", MPV_FORMAT_DOUBLE);
    mpv_observe_property(mpv, 0, "video-out-params/aspect", MPV_FORMAT_DOUBLE);
    // With a value, mpv would say nothing when a file ends as it continues, since it's paused before and after.
    mpv_observe_property(mpv, 0, "pause", MPV_FORMAT_NONE);
    mpv_observe_property(mpv, endReply, "eof-reached", MPV_FORMAT_FLAG);
    mpv_observe_property(mpv, 0, "sub-visibility", MPV_FORMAT_FLAG);
    mpv_observe_property(mpv, 0, "track-list", MPV_FORMAT_NODE);
    mpv_observe_property(mpv, 0, "audio-delay", MPV_FORMAT_DOUBLE);
    mpv_observe_property(mpv, 0, "sub-delay", MPV_FORMAT_DOUBLE);
    mpv_observe_property(mpv, 0, "sub-speed", MPV_FORMAT_DOUBLE);
    mpv_observe_property(mpv, 0, "sub-start", MPV_FORMAT_DOUBLE);
    mpv_set_wakeup_callback(mpv, [](void *ctx) {
        auto *self = static_cast<Playback *>(ctx);
        QMetaObject::invokeMethod(self, &Playback::drain, Qt::QueuedConnection);
    }, this);
    return &deck;
}
QList<mpv_handle *> Playback::handles() const {
    QList<mpv_handle *> all;
    for (const auto &deck : decks) all.append(deck->client.get());
    return all;
}
QList<mpv_handle *> Playback::audibleHandles() const {
    QList<mpv_handle *> heard{handle()};
    if (outgoing) heard.append(outgoing->client.get());
    return heard;
}

Playback::Playback(PreviewImages *provider, History &recent, bool headless) : history(recent), headless(headless), images(provider) {
    // Keep the legacy (including imported Swift) preference as a read-only fallback.
    const auto shared = settings.value("completion", "ask");
    videoCompletion = settings.value("videoCompletion", shared).toString();
    audioCompletion = settings.value("audioCompletion", shared).toString();
    auto *checkpoint = new QTimer(this);
    checkpoint->setObjectName("progressCheckpoint");
    checkpoint->setInterval(15000);
    connect(checkpoint, &QTimer::timeout, this, [this] {
        // A pause is saved by mpv's answer to it. Without one, it's saved here.
        if (!loaded || completed || (paused && !pausing) || seekInProgress()) return;
        settledPosition();
        save();
    });
    // Match PlayerModel.lastSave. A deadline from the previous file can
    // erase a watched marker within the first frames of a replay.
    connect(this, &Playback::mediaReady, checkpoint, [checkpoint] { checkpoint->start(); });
    connect(this, &Playback::progressSaved, checkpoint, [checkpoint] { checkpoint->start(); });
    connect(this, &Playback::mediaChanging, checkpoint, &QTimer::stop);
    if (settings.value("playbackSettings/rememberVolume", true).toBool())
        level = qBound(0, settings.value("volume", 80).toInt(), 100);
    unmuted = level ? level : qBound(1, settings.value("unmuted", 80).toInt(), 100);
    active = addDeck();
    if (!active) qFatal("Cannot start libmpv");
    connect(&sleep, &SleepTimer::announced, this, [this](const QString &text) { emit indicatorRequested("sleep", text, -1); });
    connect(&sleep, &SleepTimer::expired, this, &Playback::sleepExpired);
    // Cancel timer and +1 episode leave the file playing at full level.
    connect(&sleep, &SleepTimer::changed, this, [this] {
        if (sleepFade && (sleepFade->final ? !sleep.stopsAfterThisFile() : !sleep.expiring())) removeSleepFade();
    });
    connect(this, &Playback::subtitleChosen, this, [this] { ++subtitleChoices; });
    // The folder can be read before the file says whether it has a picture.
    connect(this, &Playback::mediaReady, this, &Playback::updateFollowing);
    sleepFallback.setSingleShot(true);
    connect(&sleepFallback, &QTimer::timeout, this, [this] { if (sleepFade && !sleepFade->final) stopForSleep(); });
    volumeRise.setSingleShot(true);
    volumeRise.setTimerType(Qt::PreciseTimer);
    connect(&volumeRise, &QTimer::timeout, this, &Playback::raiseVolume);
    // Counted in parts, so a busy window doesn't take itself for a slow drive.
    openingDelay.setInterval(250);
    connect(&openingDelay, &QTimer::timeout, this, [this] {
        if (++awaitedParts < 4) return;
        openingDelay.stop();
        setOpeningName(QFileInfo(awaited).fileName());
    });
    seekTimeout.setSingleShot(true);
    seekTimeout.setInterval(3000);
    connect(&seekTimeout, &QTimer::timeout, this, [this] {
        if (checkingEnd) {
            // A slow drive can still answer.
            if (seekState != SeekState::Landed) seekTimeout.start();
            else endChecked(false);
            return;
        }
        if (atEnd()) {
            finishPlayback();
            emit changed();
            return;
        }
        // A paused decoder may never send another time-pos after an imprecise seek.
        // A seek mpv never started, as in a stream that can't seek, has nothing left to wait for.
        if (seekState != SeekState::Started) {
            seekState = SeekState::Landed;
            openingLanded();
        }
        if (!scrubbing) updateEstimate();
        askForPosition();
        askIfEnded(*active);
    });
    // Right after a seek mpv may not have a time yet, and while it's paused it doesn't report the end.
    landingTimer.setInterval(50);
    connect(&landingTimer, &QTimer::timeout, this, [this] {
        if (!seekTimeout.isActive() || seekState != SeekState::Landed) return landingTimer.stop();
        if (scrubbing) return;
        askForPosition();
        askIfEnded(*active);
    });
    texturesTimeout.setSingleShot(true);
    texturesTimeout.setInterval(3000);
    // mpv keeps the textures it scaled the last video with, over 100 MB in a large window. It drops
    // them on the next draw after a rendering option changes. This option only matters with
    // interpolation, which Player never turns on.
    connect(&texturesTimeout, &QTimer::timeout, this, [this] {
        interpolationThreshold = interpolationThreshold == .01 ? .011 : .01;
        mpv_set_property_async(videoHandle(), texturesReply, "interpolation-threshold", MPV_FORMAT_DOUBLE, &interpolationThreshold);
    });
    decoderTimeout.setSingleShot(true);
    decoderTimeout.setInterval(300);
    // Without a picture to return to, the decoder changes back without a seek.
    connect(&decoderTimeout, &QTimer::timeout, this, [this] {
        decoderSeek = DecoderSeek::Started;
        askForSeeking();
    });
    resumeTimeout.setSingleShot(true);
    resumeTimeout.setInterval(1000);
    connect(&resumeTimeout, &QTimer::timeout, this, [this] {
        // mpv's word may be here already, if this thread was busy.
        drain();
        // decoderSettled() looks after a decoder change.
        if (!resumeAfterSeek || decoderSeek != DecoderSeek::No) return;
        resumeAfterSeek = false;
        if (sendPaused(false) >= 0) return;
        paused = true;
        emit changed();
    });
    outputSettling.setSingleShot(true);
    outputSettling.setInterval(1000);
    connect(&outputSettling, &QTimer::timeout, this, &Playback::updateOutput);
    devicesSettling.setObjectName("outputDevices");
    devicesSettling.setSingleShot(true);
    devicesSettling.setInterval(300);
    connect(&devicesSettling, &QTimer::timeout, this, [this] {
        for (const auto &deck : decks) reopenOutput(*deck);
    });
    scrubTimer.setSingleShot(true);
    connect(&scrubTimer, &QTimer::timeout, this, &Playback::previewScrub);
    // A single decoder services both passes. While moving, only decode keyframes.
    refine.setSingleShot(true);
    refine.setInterval(140);
    connect(&refine, &QTimer::timeout, this, [this] {
        if (previewApproximate || previewUsec != desiredUsec) startPreview(false);
    });
}
Playback::~Playback() {
    for (auto *mpv : handles()) mpv_set_wakeup_callback(mpv, nullptr, nullptr);
    MediaExtraction::stop(decoder);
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
void Playback::saveScreenshot(const QString &folder, bool withSubtitles) {
    if (!loaded || !hasVideo) return;
    capturing.ask([folder] {
        const QFileInfo destination(folder);
        return destination.isAbsolute() && destination.isDir() && destination.isWritable();
    }, [=](bool usable) {
        // Let mpv capture the current frame and number repeated shots without overwriting.
        const char *args[] = {"screenshot", withSubtitles ? "subtitles" : "video", nullptr};
        if (usable && mpv_set_property_string(handle(), "screenshot-dir", folder.toUtf8().constData()) >= 0) {
            if (withSubtitles) textScaleForScreenshot();
            if (mpv_command_async(handle(), screenshotReply, args) >= 0) {
                ++shotsToTake;
                ++shotsToSave;
                return;
            }
            screenshotTaken();
        }
        fail(tr("Couldn’t save the screenshot. Check the folder in Settings → Video."));
    });
}
void Playback::setTextScale(double scale) {
    if (panelTextScale == scale) return;
    panelTextScale = scale;
    if (!plainTextScale) applyTextScale();
}
void Playback::applyTextScale(quint64 reply) {
    int withWindow = panelTextScale == 0;
    double scale = withWindow ? 1 : panelTextScale;
    mpv_set_property_async(videoHandle(), 0, "sub-scale-with-window", MPV_FORMAT_FLAG, &withWindow);
    // The second subtitle keeps the main line's size.
    mpv_set_property_async(videoHandle(), 0, "secondary-sub-scale", MPV_FORMAT_DOUBLE, &scale);
    mpv_set_property_async(videoHandle(), reply, "sub-scale", MPV_FORMAT_DOUBLE, &scale);
}
void Playback::textScaleForScreenshot() {
    // A screenshot has no black bars, so its text is as large with a panel as without one. mpv draws both with the same
    // setting. It says when it has the picture, and saving that can take much longer.
    if (panelTextScale == 0 || panelTextScale == 1 || plainTextScale) return;
    plainTextScale = pictureHeld = true;
    emit frameRequested();
    mpv_request_log_messages(videoHandle(), "v");
    double scale = 1;
    mpv_set_property_async(videoHandle(), 0, "secondary-sub-scale", MPV_FORMAT_DOUBLE, &scale);
    mpv_set_property_async(videoHandle(), 0, "sub-scale", MPV_FORMAT_DOUBLE, &scale);
}
void Playback::screenshotTaken() {
    if (shotsToTake || !plainTextScale) return;
    plainTextScale = false;
    mpv_request_log_messages(videoHandle(), "no");
    applyTextScale(textScaleReply);
}
void Playback::fail(QString message) { error = std::move(message); emit changed(); }
void Playback::rendererReady(bool software) {
    emit rendererConfigured(software);
    if (ready) return;
    ready = true;
    if (!file.isEmpty()) load();
}
void Playback::chooseFile() {
    const QString path = mediaChooser ? mediaChooser() : QFileDialog::getOpenFileName(nullptr, tr("Open media"));
    if (!path.isEmpty()) open(path);
}
void Playback::chooseSubtitles() {
    const QString path = QFileDialog::getOpenFileName(nullptr, tr("Open subtitles"), {}, tr("Subtitles (*.srt *.ass *.ssa *.vtt *.sub)"));
    if (!path.isEmpty()) addSubtitles(path);
}
void Playback::lookAtDragged(const QList<QUrl> &urls) {
    const auto answer = [this](bool opens) {
        if (std::exchange(draggedOpens, opens) != opens) emit draggedOpensChanged();
    };
    dragging.drop();
    answer(false);
    if (urls.size() != 1 || !urls.first().isLocalFile()) return;
    const QFileInfo info(urls.first().toLocalFile());
    if (History::supportsMedia(info)) dragging.ask([info] { return info.isFile() && info.isReadable(); }, answer);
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
// mpv reads the file before it answers, so only a thread that can wait for the drive asks. By then, another file can be
// open, and nobody wants it any more.
static bool addTrack(const std::shared_ptr<mpv_handle> &client, const DriveQuestion::Wanted &wanted, const QString &path, const char *flags,
                     const QString &title = {}, const QString &language = {}) {
    QByteArrayList words{"sub-add", path.toUtf8(), flags};
    if (!title.isEmpty()) words << title.toUtf8() << language.toUtf8();
    std::vector<const char *> args;
    for (const auto &word : std::as_const(words)) args.push_back(word.constData());
    args.push_back(nullptr);
    return client && wanted && mpv_command(client.get(), args.data()) >= 0;
}
std::shared_ptr<mpv_handle> Playback::newClient() const { return {mpv_create_client(handle(), nullptr), mpv_destroy}; }
void Playback::addSubtitles(const QString &path, const std::function<void(bool)> &added) {
    const auto refuse = [this, added](const QString &reason) {
        fail(reason);
        if (added) added(false);
    };
    if (!loaded) return refuse(tr("Open media before adding subtitles."));
    struct Found {
        QString path;
        bool loaded = false;
    };
    adding.ask([path, client = newClient()](const DriveQuestion::Wanted &wanted) {
        const QFileInfo info(path);
        if (!info.isFile() || !info.isReadable()) return Found{};
        const auto found = info.canonicalFilePath();
        return Found{found, addTrack(client, wanted, found, "select")};
    }, [=](const Found &found) {
        if (found.path.isEmpty()) return refuse(tr("Cannot read %1").arg(path));
        if (!found.loaded) return refuse(tr("Cannot load subtitles from %1").arg(path));
        mpv_set_property_string(handle(), "sub-visibility", "yes");
        refreshTracks();
        emit subtitleChosen();
        if (!record.externalSubtitles.contains(found.path)) record.externalSubtitles.append(found.path);
        record.subtitleKey = subtitleKey;
        for (const auto &entry : std::as_const(subtitleTracks))
            if (entry.toMap()["selected"].toBool()) TrackPreferences::remember(false, entry.toMap());
        save();
        if (added) added(true);
    });
}
void Playback::setVolume(int value) {
    value = qBound(0, value, 100);
    if (loaded) emit indicatorRequested(value ? "volume" : "muted",
        value ? tr("Volume %1%").arg(value) : tr("Muted"), value / 100.);
    if (level == value) return;
    level = value;
    if (level) unmuted = level;
    bool rebuilt = false;
    for (const auto &deck : decks)
        if (deck->equalizer->setVolume(level, speed()) && next && deck.get() == next->deck) rebuilt = true;
    raiseVolume();
    // The shape of the fades depends on the volume. Replaced filters lose the cued sound,
    // but a limiter that changes in place keeps the scheduled fades.
    if (next && (rebuilt || next->linear != Crossfade::linear(level, sound.levels))) uncueNext();
    protectBlend(false);
    placeSleepFade();
    if (settings.value("playbackSettings/rememberVolume", true).toBool()) {
        settings.setValue("volume", level);
        settings.setValue("unmuted", unmuted);
    }
    emit volumeChanged();
}
void Playback::raiseVolume() {
    int soonest = -1;
    for (const auto &deck : decks) {
        // The next track waits paused, and fades in from silence.
        if (next && next->deck == deck.get()) deck->equalizer->raiseVolumeNow();
        const int left = deck->equalizer->raiseVolume(deck->paused());
        if (left >= 0) soonest = soonest < 0 ? left : qMin(soonest, left);
    }
    if (soonest >= 0) volumeRise.start(soonest);
}
void Playback::setSpeed(double value) {
    if (!loaded || !std::isfinite(value)) return;
    const int steps = qRound(qBound(minimumSpeed, value, maximumSpeed) * 1000);
    if (steps != speedSteps) {
        double rate = steps / 1000.;
        if (mpv_set_property(handle(), "speed", MPV_FORMAT_DOUBLE, &rate) < 0) {
            fail(tr("Could not change playback speed."));
            return;
        }
        // Keep the outgoing and preloaded tracks in step through a crossfade.
        for (const auto &deck : decks)
            if (deck.get() != active) mpv_set_property(deck->client.get(), "speed", MPV_FORMAT_DOUBLE, &rate);
        speedSteps = steps;
        emit speedChanged();
    }
    emit indicatorRequested("speed", tr("Speed %1").arg(speedText()), -1);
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
    if (!audio) {
        chooseTrack(false, next == tracks.size() ? 0 : tracks[next].toMap()["trackId"].toInt());
        return;
    }
    // Pass over the tracks mpv can't decode. A choice that fails changes the list, so walk a copy.
    const auto order = tracks.mid(next) + tracks.mid(0, next);
    QVariantMap failed;
    for (const auto &entry : order) {
        const auto track = entry.toMap();
        // Back at the only track that plays.
        if (track["selected"].toBool() && !failed.isEmpty()) break;
        if (track["decodable"].toBool() && pickTrack(true, track["trackId"].toInt())) return;
        if (failed.isEmpty()) failed = track;
    }
    announceUndecodable(failed);
}
void Playback::chooseTrack(bool audio, int id) {
    if (!loaded) return;
    for (const auto &entry : std::as_const(audioTracks)) {
        const auto track = entry.toMap();
        if (!audio || track["trackId"].toInt() != id) continue;
        if (!track["decodable"].toBool() || !pickTrack(true, id)) announceUndecodable(track);
        return;
    }
    if (!audio) pickTrack(false, id);
}
void Playback::announceUndecodable(const QVariantMap &track) {
    const auto format = audioFormat(track["codec"].toString());
    const auto label = track["label"].toString();
    emit indicatorRequested("audio", tr("Player can’t decode %1").arg(format.isEmpty() ? label : tr("%1 (%2)").arg(label, format)), -1);
}
bool Playback::pickTrack(bool audio, int id) {
    const auto &tracks = audio ? audioTracks : subtitleTracks;
    int index = 0;
    while (index < tracks.size() && tracks[index].toMap()["trackId"].toInt() != id) ++index;
    if ((audio || id) && index == tracks.size()) return false;
    const auto choice = id ? tracks.at(index).toMap() : QVariantMap{};
    // One track can't be shown twice, so the second subtitle makes way. Subtitles off turns off both lines.
    if (!audio && (!id || id == secondSubtitleId()) && secondSubtitleId() && setSecondTrack(0))
        record.secondSubtitleKey = QStringLiteral("off");
    // Also when this file has no second subtitle, so the next one doesn't show one alone.
    if (!audio && !id) TrackPreferences::rememberSecond({});
    if (!selectTrack(audio, id)) return false;
    if (!audio) emit subtitleChosen();
    TrackPreferences::remember(audio, choice);
    if (audio) record.audioKey = audioKey;
    else record.subtitleKey = id ? subtitleKey : "off";
    save();
    const QString label = !id ? tr("Subtitles off") :
        (audio ? tr("Audio %1/%2 · %3") : tr("Subtitles %1/%2 · %3"))
            .arg(index + 1).arg(tracks.size()).arg(choice["label"].toString());
    emit indicatorRequested(audio ? "audio" : "cc", label, -1);
    return true;
}
int Playback::secondSubtitleId() const {
    for (const auto &entry : subtitleTracks)
        if (entry.toMap()["secondary"].toBool()) return entry.toMap()["trackId"].toInt();
    return 0;
}
bool Playback::setSecondTrack(int id) {
    const auto value = id ? QByteArray::number(id) : QByteArray("no");
    // A track shown as it is relies on mpv's own placement at the top. Only SecondSubtitles' copies place themselves.
    mpv_set_property_string(handle(), "secondary-sub-ass-override", "strip");
    if (mpv_set_property_string(handle(), "secondary-sid", value.constData()) < 0) return false;
    refreshTracks();
    emit secondChosen();
    return true;
}
void Playback::chooseSecondTrack(int id) {
    if (!loaded) return;
    QVariantMap choice;
    if (id) {
        for (const auto &entry : std::as_const(subtitleTracks))
            if (entry.toMap()["trackId"].toInt() == id) choice = entry.toMap();
        if (choice.isEmpty() || choice["selected"].toBool()) return;
    }
    if (id != secondSubtitleId() && !setSecondTrack(id)) return;
    TrackPreferences::rememberSecond(choice);
    record.secondSubtitleKey = id ? secondSubtitleKey : QStringLiteral("off");
    save();
    emit indicatorRequested("cc", id ? tr("Second subtitle · %1").arg(choice["label"].toString()) : tr("Second subtitle off"), -1);
}
bool Playback::selectTrack(bool audio, int id) {
    const int previous = audio ? selectedTrack(audioTracks) : -1;
    // mpv closes a file that has neither a picture nor sound left, before another track can be chosen.
    if (audio && id && id != previous && !showsPicture() && !decoderStarts(id)) {
        undecodable.insert(id);
        refreshTracks();
        return false;
    }
    if (audio) {
        endBlend();
        // The next track may follow this choice, so prepare it again.
        dropNext();
        // The new track's level applies before the chain is written for the switch.
        setLoudness(loudness.streamChanged(loudnessStream(id)));
        active->equalizer->commit();
        // Choosing the same track again changes nothing in mpv.
        reopenOutput(*active);
    }
    if (switchTrack(audio ? "aid" : "sid", id) < 0) return false;
    if (!audio && id) mpv_set_property_string(handle(), "sub-visibility", "yes");
    refreshTracks();
    // mpv opened the decoder before it returned, and deselected the track if that failed.
    if (!audio || !id || selectedTrack(audioTracks) == id) return true;
    undecodable.insert(id);
    // Bring back what was playing.
    if (previous < 0 || previous == id || !selectTrack(true, previous)) refreshTracks();
    return false;
}
int Playback::switchTrack(const char *property, int id) {
    const auto value = id ? QByteArray::number(id) : QByteArray("no");
    // A seek can follow before mpv reports the change.
    active->tracks = Deck::Tracks::Switched;
    int result = MPV_ERROR_UNINITIALIZED;
    if (auto *reader = active->reader.get(); reader && seekWaits()) {
        // mpv would begin that seek while it reads the file again, and go on at a later keyframe. So it takes the change
        // and the seek as one. The change's answer comes in order, where a plain call would go ahead of the seek.
        const bool sent = sendSeek(seekTarget, [&] {
            const char *text = value.constData();
            result = mpv_set_property_async(reader, 0, property, MPV_FORMAT_STRING, &text);
        }) >= 0;
        mpv_wait_async_requests(reader);
        // The next list of tracks shows this change, whose seek is already sent.
        if (result >= 0 && sent) active->selection.clear();
    }
    if (result < 0) {
        result = mpv_set_property_string(handle(), property, value.constData());
        if (betweenRequests) betweenRequests();
    }
    return result;
}
bool Playback::showsPicture() const {
    int64_t id = 0;
    return mpv_get_property(handle(), "current-tracks/video/id", MPV_FORMAT_INT64, &id) >= 0;
}
bool Playback::decoderStarts(int id) const {
    for (const auto &entry : audioTracks) {
        const auto track = entry.toMap();
        if (track["trackId"].toInt() != id) continue;
        const auto external = track["external"].toString();
        // mpv reads some formats itself and can number their streams differently.
        for (const auto &stream : streams.value(external.isEmpty() ? file : external))
            if (stream.index == track["stream"].toInt() && stream.codec == track["codec"].toString()) return stream.starts;
    }
    return true;
}
int Playback::externalTrack(const QString &path) const {
    if (path.isEmpty()) return -1;
    for (const auto &entry : subtitleTracks) {
        const auto track = entry.toMap();
        const auto external = track.value("external").toString();
        if (!external.isEmpty() && samePath(external, path)) return track.value("trackId").toInt();
    }
    return -1;
}

bool Playback::isOpen(const QString &video) const { return !file.isEmpty() && samePath(file, video); }

void Playback::attachGenerated(const GeneratedSubtitle &track, bool select, const GeneratedSubtitle::Attached &done) {
    attachGenerated(track, record.generatedSubtitles().value(track.id), select, done);
}

void Playback::attachGenerated(const GeneratedSubtitle &track, const GeneratedSubtitle &old, bool select, const GeneratedSubtitle::Attached &done) {
    if (!loaded) return done(false);
    const bool there = externalTrack(track.path) >= 0;
    adding.ask([=, file = file, client = newClient()](const DriveQuestion::Wanted &wanted) {
        return track.usable(file) && (there || addTrack(client, wanted, track.path, "auto", track.title(), track.language));
    }, [=, choices = subtitleChoices](bool added) {
        // What the viewer chose meanwhile counts more.
        done(added && showGenerated(track, old, select && choices == subtitleChoices));
    });
}

bool Playback::showGenerated(const GeneratedSubtitle &track, const GeneratedSubtitle &old, bool select) {
    const int oldId = old.path != track.path ? externalTrack(old.path) : -1;
    const bool replacing = oldId > 0 && subtitleKey == PlaybackStore::trackKey(false, 0, -1, {}, {}, {}, old.path);
    int visible = 1;
    mpv_get_property(handle(), "sub-visibility", MPV_FORMAT_FLAG, &visible);
    refreshTracks();
    const int id = externalTrack(track.path);
    if (id < 0 || ((select || replacing) && switchTrack("sid", id) < 0)) return false;
    // Move the timing before refreshing the selected key. SubtitleSync can
    // immediately request a temporary rendered track for scoped shifts.
    record.rememberGenerated(track);
    // A replaced second subtitle carries on as the new copy, unless that is now the main track.
    if (oldId > 0 && oldId != id && oldId == secondSubtitleId()) {
        if (select) record.secondSubtitleKey = QStringLiteral("off");
        setSecondTrack(select ? 0 : id);
    }
    if (oldId > 0 && oldId != id) {
        const auto value = QByteArray::number(oldId);
        const char *args[] = {"sub-remove", value.constData(), nullptr};
        mpv_command(handle(), args);
    }
    if (select) mpv_set_property_string(handle(), "sub-visibility", "yes");
    refreshTracks();
    record.subtitleKey = !select && (!visible || subtitleKey.isEmpty()) ? QStringLiteral("off") : subtitleKey;
    save();
    return true;
}

bool Playback::keepGenerated(const GeneratedSubtitle &track) {
    const auto old = record.generatedSubtitles().value(track.id);
    // They stay with the video even if it closes before mpv has read them. One that's still opening loads them with its
    // other subtitles.
    record.rememberGenerated(track);
    if (loaded) attachGenerated(track, old, false, [](bool) {});
    return store.save(file, record);
}

void Playback::restoreTracks() {
    refreshTracks();
    // mpv closes a file without a picture when it changes to a track it can't decode.
    QStringList heard;
    for (const auto &entry : std::as_const(audioTracks)) {
        const auto track = entry.toMap();
        const auto external = track["external"].toString();
        heard << (external.isEmpty() ? file : external);
    }
    if (showsPicture() || (heard.size() == 1 && selectedTrack(audioTracks) >= 0)) heard.clear();
    if (heard.isEmpty() && record.externalSubtitles.isEmpty()) return chooseTracks();
    QStringList known;
    for (const auto &track : std::as_const(subtitleTracks))
        if (const auto external = track.toMap()["external"].toString(); !external.isEmpty()) known << external;
    struct Found {
        QList<GeneratedSubtitle> moved;
        QHash<QString, QList<AudioStream>> streams;
    };
    // mpv reads a subtitle file before it answers, so it's asked by the thread that waits for the drive.
    restoring.ask([file = file, record = record, heard, known, client = newClient()](const DriveQuestion::Wanted &wanted) mutable {
        Found found;
        for (const auto &path : std::as_const(heard))
            if (!found.streams.contains(path)) found.streams.insert(path, audioStreams(path));
        QSet<QString> skip;
        for (const auto &track : record.generatedSubtitles()) {
            if (!track.current(file)) {
                skip.insert(track.path);
                continue;
            }
            if (!track.read(track.path).isEmpty()) continue;
            if (track.path == track.cache || track.read(track.cache).isEmpty()) {
                skip.insert(track.path);
                continue;
            }
            found.moved << track;
            record.useCache(track);
        }
        for (const auto &external : std::as_const(record.externalSubtitles)) {
            const QFileInfo info(external);
            if (skip.contains(external) || !info.isAbsolute() || !info.isFile() || !info.isReadable() ||
                std::any_of(known.cbegin(), known.cend(), [&](const QString &path) { return QFileInfo(path) == info; })) continue;
            addTrack(client, wanted, external, "auto");
        }
        return found;
    }, [this](const Found &found) {
        streams = found.streams;
        for (const auto &track : found.moved) record.useCache(track);
        refreshTracks();
        chooseTracks();
    });
}
void Playback::chooseTracks() {
    for (bool audio : {true, false}) {
        const auto &key = audio ? record.audioKey : record.subtitleKey;
        const int id = TrackPreferences::preferred(audio, audio ? decodable(audioTracks) : subtitleTracks, key);
        // A blend has already started with the right audio track.
        if (audio && std::any_of(audioTracks.cbegin(), audioTracks.cend(), [id](const QVariant &track) {
            const auto fields = track.toMap();
            return fields["trackId"].toInt() == id && fields["selected"].toBool();
        })) continue;
        if (id >= 0) selectTrack(audio, id);
    }
    if (const int second = TrackPreferences::preferredSecond(subtitleTracks, record.secondSubtitleKey, selectedTrack(subtitleTracks)); second > 0)
        setSecondTrack(second);
    // Not every mpv moves on by itself when it can't decode its first choice.
    for (const auto &track : decodable(audioTracks))
        if (selectedTrack(audioTracks) < 0) selectTrack(true, track.toMap()["trackId"].toInt());
    emit tracksRestored();
}
void Playback::applyTiming(bool audio, const QString &key) {
    double &delay = audio ? audioDelay : subtitleDelay;
    delay = key.isEmpty() ? 0 : record.delay(audio, key);
    mpv_set_property(handle(), audio ? "audio-delay" : "sub-delay", MPV_FORMAT_DOUBLE, &delay);
    if (!audio) {
        double rate = key.isEmpty() ? 1 : record.subtitleRate(key);
        mpv_set_property(handle(), "sub-speed", MPV_FORMAT_DOUBLE, &rate);
        // mpv's own notice of the change is ignored while a file opens.
        if (subtitleSpeed != rate) {
            subtitleSpeed = rate;
            emit subtitleSpeedChanged();
        }
        emit subtitleTimingChanged();
    }
    emit changed();
}
void Playback::requestTracks() {
    // Without room for the request, mpv is asked and waited for.
    if (mpv_get_property_async(handle(), trackListReply | ++trackReads << seekShift, "track-list", MPV_FORMAT_NODE) < 0)
        refreshTracks();
}
void Playback::refreshTracks() {
    // A queued notification may describe a previous selection. Read the current list. An answer still on its way
    // to an earlier request is older than this.
    ++trackReads;
    mpv_node tracks{};
    if (mpv_get_property(handle(), "track-list", MPV_FORMAT_NODE, &tracks) < 0) return;
    readTracks(tracks);
    mpv_free_node_contents(&tracks);
}
Playback::Tracks Playback::listTracks(const mpv_node &tracks) const {
    Tracks found;
    const auto generated = record.generatedSubtitles();
    const auto &codecs = decoders(handle());
    if (tracks.format == MPV_FORMAT_NODE_ARRAY) {
        for (int i = 0; i < tracks.u.list->num; ++i) {
            const auto &track = tracks.u.list->values[i];
            if (track.format != MPV_FORMAT_NODE_MAP) continue;
            QString type, name, language, codec, external;
            int id = 0, stream = -1, slot = 0;
            bool selected = false, albumArt = false;
            QVariantMap metadata;
            const auto &fields = *track.u.list;
            for (int j = 0; j < fields.num; ++j) {
                const QByteArray key(fields.keys[j]);
                const auto &v = fields.values[j];
                if (key == "id" && v.format == MPV_FORMAT_INT64) id = int(v.u.int64);
                if (key == "ff-index" && v.format == MPV_FORMAT_INT64) stream = int(v.u.int64);
                if (key == "main-selection" && v.format == MPV_FORMAT_INT64) slot = int(v.u.int64);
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
            if (selected) found.selection += type.toUtf8() + ' ' + QByteArray::number(id) + ' ' + QByteArray::number(slot) + '\n';
            if (type == "video" && !albumArt) found.video = true;
            if (type == "video" && albumArt && external.isEmpty()) found.cover = true;
            if (type != "audio" && type != "sub") continue;
            // A retimed track replaces the rendered cues, never the user's selection.
            if (type == "sub" && id == renderedSubtitleId) {
                found.rendered = selected;
                continue;
            }
            // mpv reports the path with the system's separators, backslashes on Windows.
            if (const auto copy = QDir::cleanPath(QDir::fromNativeSeparators(external)); type == "sub" && secondCopies.contains(copy)) {
                found.copies.insert(copy, id);
                if (selected && slot == 1) {
                    found.secondRendered = true;
                    found.secondCopy = copy;
                }
                continue;
            }
            // "selected" stays the main track. The second subtitle has its own flag.
            const bool secondary = type == "sub" && selected && slot == 1;
            if (secondary) selected = false;
            if (type == "sub" && !external.isEmpty()) {
                for (const auto &result : generated) {
                    if (!samePath(result.path, external)) continue;
                    name = result.title();
                    language = result.language;
                    metadata.insert("generated", true);
                    if (!result.translatedFrom.isEmpty()) metadata.insert("translationId", result.id);
                    if (!result.parts.isEmpty()) metadata.insert("mixed", true);
                    break;
                }
            }
            const auto key = PlaybackStore::trackKey(type == "audio", id, stream, codec, name, language, external);
            if (selected) (type == "audio" ? found.audioKey : found.subtitleKey) = key;
            if (secondary) found.secondKey = key;
            if (type == "sub") metadata.insert("secondary", secondary);
            metadata.insert("stream", stream);
            metadata.insert("external", external);
            metadata.insert("codec", codec);
            metadata.insert("title", name);
            metadata.insert("lang", language);
            if (name.isEmpty()) name = tr("Track %1").arg(id);
            if (!language.isEmpty() && !metadata.contains("generated")) name += " · " + language;
            if (type == "audio") metadata.insert("decodable", selected || codecs.isEmpty() || codecs.contains(codec));
            auto &list = type == "audio" ? found.audio : found.subtitles;
            metadata.insert("trackId", id);
            metadata.insert("key", key);
            metadata.insert("label", name);
            metadata.insert("selected", selected);
            list.append(metadata);
        }
    }
    return found;
}
void Playback::readTracks(const mpv_node &tracks) {
    const auto found = listTracks(tracks);
    hasVideo = found.video;
    audioTracks = found.audio;
    subtitleTracks = found.subtitles;
    if (!active->selection.isEmpty() && active->selection != found.selection) {
        active->tracks = Deck::Tracks::Switched;
        // mpv changed it by itself, maybe ahead of a seek that it hasn't begun, so send that one again.
        if (seekWaits()) sendSeek(seekTarget);
    }
    active->selection = found.selection;
    // FFmpeg has a decoder for these, but it refused the track.
    if (!undecodable.isEmpty()) for (auto &row : audioTracks) {
        auto fields = row.toMap();
        if (!fields["selected"].toBool() && undecodable.contains(fields["trackId"].toInt())) fields["decodable"] = false;
        row = fields;
    }
    const QString audio = found.audioKey;
    QString subtitle = found.subtitleKey;
    if (found.rendered) {
        subtitle = subtitleKey;
        for (auto &row : subtitleTracks) {
            auto fields = row.toMap();
            fields["selected"] = fields.value("key").toString() == subtitle;
            row = fields;
        }
    }
    // A retimed copy shows in place of the second track, which stays the viewer's choice.
    // A copy stays known from its sub-add until mpv lists it and then no longer does, so none is ever lost track of.
    for (auto it = secondCopies.begin(); it != secondCopies.end();) {
        const int id = found.copies.value(it.key(), -1);
        if (it.value() > 0 && id < 0) {
            QFile::remove(it.key());
            it = secondCopies.erase(it);
        } else {
            it.value() = id;
            ++it;
        }
    }
    secondCopyShown = found.secondCopy;
    secondSubtitleKey = found.secondRendered ? secondSubtitleKey : found.secondKey;
    if (found.secondRendered) {
        for (auto &row : subtitleTracks) {
            auto fields = row.toMap();
            fields["secondary"] = !secondSubtitleKey.isEmpty() && fields.value("key").toString() == secondSubtitleKey;
            row = fields;
        }
    }
    audioCover = found.cover && !hasVideo ? HistoryStills::url(file, 0) : QString();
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
    // An episode order that arrives late changes what autoplay opens next.
    updateFollowing();
}

void Playback::scanFolder(int direction) {
    const QFileInfo current(file);
    stepping = direction != 0;
    scanning.askLater([current] {
        auto files = History::folderFiles(current.dir());
        if (!files.contains(current.fileName())) files.prepend(current.fileName());
        return files;
    }, [this, current, direction](const QStringList &files) {
        episodes = files;
        episode = episodes.indexOf(current.fileName());
        updateOrder();
        emit folderChanged();
        updateFollowing();
        const bool finding = std::exchange(findingNext, false);
        const bool advance = std::exchange(advanceAfterScan, false);
        stepping = false;
        if (direction) { openAdjacent(direction); return; }
        // Only the scan the end of the file asked for opens what follows. A scan that comes back after the
        // sleep timer stopped this file, or after it ended, opens nothing.
        if ((completed ? !advance : !finding) || clipEditing || episode < 0) return;
        QString path;
        if (!autoplayFollowing(&path)) {
            noBlend = true;
            // A file timer ends with the last file there is.
            if (completed && sleep.countsFiles()) stopForSleep();
            return;
        }
        if (!completed) prepareNext(path);
        else if (completionPolicy() == "always") find(path, [this](const MediaFile &found) { openFound(found, -1, {}); });
        else if (completionPolicy() == "ask") {
            nextFile = QFileInfo(path).fileName();
            emit completionChanged();
        }
    });
}
int Playback::autoplayFollowing(QString *path) const {
    // Manual navigation spans the folder. Autoplay follows the same media groups as History.
    const QFileInfo current(file);
    const auto candidates = history.playbackFiles(current, episodes, !hasVideo);
    const int following = hasVideo && ordering ? ordering->adjacent(file, candidates, 1)
                                               : candidates.indexOf(current.fileName()) + 1;
    if (following < 0 || following >= candidates.size()) return 0;
    if (path) *path = current.dir().filePath(candidates.at(following));
    // Episode order can differ from name order.
    return hasVideo && ordering ? qMax(1, ordering->later(file, candidates)) : int(candidates.size()) - following;
}
void Playback::updateFollowing() {
    if (loaded && episode >= 0) sleep.setFollowing(autoplayFollowing(nullptr));
    updateUpcoming();
}
void Playback::updateUpcoming() {
    // A file still loading keeps what was wanted, so a measurement of it isn't cancelled first.
    if (!loaded) return;
    QString path;
    if (hasVideo && episode >= 0) {
        const auto policy = completionPolicy();
        // Pressing Next under Return to history or Never load next should start corrected too.
        if (policy == "always" || policy == "ask") autoplayFollowing(&path);
        // Next follows the whole folder, and a song after the video isn't worth reading.
        else if (nextIndex >= 0 && nextIndex < episodes.size() &&
                 !audioSuffixes().contains(QFileInfo(episodes.at(nextIndex)).suffix().toLower()))
            path = QFileInfo(file).dir().filePath(episodes.at(nextIndex));
    }
    loudness.setNext(path);
    if (upcoming == path) return;
    upcoming = path;
    emit upcomingChanged();
}
int Playback::loudnessStream(int trackId) const {
    for (const auto &track : std::as_const(audioTracks)) {
        const auto fields = track.toMap();
        if (fields["trackId"].toInt() == trackId)
            return fields["external"].toString().isEmpty() ? fields.value("stream", -1).toInt() : -1;
    }
    return -1;
}
namespace {
// mpv's own A-B loop returns to the start once playback reaches the end, rebuilding the filters
// at their written values. Writing a gain changed in place this long before then is in time.
constexpr double loopLead = .6;
}
bool Playback::nearLoopEnd() const {
    return abLoop.looping() && position < abLoop.end() && abLoop.end() - position < loopLead * speed();
}
bool Playback::shortLoop() const {
    return abLoop.looping() && abLoop.end() - abLoop.start() < 3 * loopLead * speed();
}
bool Playback::applyLoudness(double dB, bool rewrite) {
    if (!loaded) return true;
    // Just before the loop returns, a ramp holds at what was written, so the repeat starts there.
    // The ramp tries the same step again on its next tick.
    if (nearLoopEnd() && !shortLoop()) return false;
    const bool done = setGain(dB, rewrite);
    // A loop too short to hold in writes every step.
    if (shortLoop()) commitEqualizer();
    return done || shortLoop();
}
void Playback::setLoudness(double dB) {
    // A new audio track sets its gain at once; the commit that follows writes it for mpv's rebuild.
    if (loaded) setGain(dB, true);
}
bool Playback::setGain(double dB, bool rewrite) {
    const bool installed = active->equalizer->isInstalled();
    const bool done = active->equalizer->setGain(dB, rewrite);
    // mpv appends a new chain after the playing fades.
    if (!installed && active->equalizer->isInstalled()) placeSleepFade();
    return done;
}
void Playback::commitEqualizer() {
    if (active->equalizer->uncommitted()) active->equalizer->commit();
}
void Playback::setEvenLoudness(bool enabled) { loudness.setEnabled(enabled); }
void Playback::openEpisode(int index) { openEpisode(index, {}); }
void Playback::openEpisode(int index, const std::function<void()> &opened) {
    if (index >= 0 && index < episodes.size() && index != episode)
        openAt(QFileInfo(file).dir().filePath(episodes.at(index)), -1, opened);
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
    openEpisode(index, [=] { emit indicatorRequested(icon, message, -1); });
}
void Playback::toggleSubtitles() {
    if (loaded) emit subtitleChosen();
    command({"cycle", "sub-visibility"});
}
void Playback::stepFrame(bool back) {
    if (!back) {
        backstepAfterRestart = false;
        command({"frame-step"});
        return;
    }
    if (backstepAfterRestart) return;
    // mpv can discard a step back during a seek.
    if (seekState != SeekState::Landed) { backstepAfterRestart = true; return; }
    // Both switching decoders and stepping back seek in mpv, which rebuilds
    // the audio filters from their last written levels.
    active->equalizer->commit();
    // The step is a seek of mpv's own, so send one before it.
    if (active->tracks == Deck::Tracks::Switched && sendSeek(exactPosition()) >= 0) { backstepAfterRestart = true; return; }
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
    // The equalizer may have changed while inspecting frames.
    active->equalizer->commit();
    const auto mode = std::exchange(savedDecoder, {});
    const char *value = mode.constData();
    // mpv puts its seek in place of one that waits, so the change has to reach it before any seek that follows.
    if (mpv_set_property_async(handle(), 0, "hwdec", MPV_FORMAT_STRING, &value) < 0) {
        savedDecoder = mode;
        return;
    }
    // The reply comes after anything an earlier step left behind.
    mpv_get_property_async(handle(), decoderReply, "hwdec", MPV_FORMAT_STRING);
    decoderSeek = DecoderSeek::Requested;
    decoderTimeout.start();
    // It also replaces one sent before it that mpv has yet to finish, so send that again.
    if (seekState != SeekState::Landed) sendSeek(seekTarget);
}
void Playback::askForSeeking() {
    mpv_get_property_async(handle(), decoderReply, "seeking", MPV_FORMAT_FLAG);
}
void Playback::decoderSettled(const mpv_event &event) {
    const auto *property = static_cast<mpv_event_property *>(event.data);
    // Another seek is on its way, and playback starts after that one.
    if (event.error >= 0 && property->format == MPV_FORMAT_FLAG && *static_cast<int *>(property->data)) {
        decoderTimeout.start();
        return;
    }
    decoderSeek = DecoderSeek::No;
    decoderTimeout.stop();
    resumeIfWaiting();
}
void Playback::resumeIfWaiting() {
    // setPaused() goes on waiting if another seek has yet to start.
    if (!resumeAfterSeek || setPaused(false) >= 0) return;
    paused = true;
    emit changed();
}
bool Playback::pausedNow() const { return (unproven ? !playOn : active->paused()) && !resumeAfterSeek; }
bool Playback::waitsForPlay() const { return (unproven ? !playOn : active->pause == Deck::Pause::Asked) && !resumeAfterSeek; }
bool Playback::atEnd() const {
    return active->ended && seekState != SeekState::Sent && seekState != SeekState::Accepted;
}
void Playback::Deck::repeatPause() const {
    if (pause != Pause::Asked) return;
    int flag = 1;
    mpv_set_property_async(client.get(), 0, "pause", MPV_FORMAT_FLAG, &flag);
}
int Playback::setPaused(bool value) {
    if (unproven) playOn = !value;
    // It takes effect where the jump ends up.
    if (checkingEnd) return 0;
    // mpv takes every request that waits before it starts a seek, which is what clears the old sound.
    // Sent now, the start could come first and let some of that sound out.
    resumeAfterSeek = !value && (decoderSeek != DecoderSeek::No || seekState == SeekState::Sent || seekState == SeekState::Accepted);
    if (resumeAfterSeek) {
        if (!resumeTimeout.isActive()) resumeTimeout.start();
        return 0;
    }
    resumeTimeout.stop();
    return sendPaused(value);
}
int Playback::sendPaused(bool value) {
    int flag = value;
    int result = 0;
    for (auto *deck : {active, outgoing}) {
        if (!deck) continue;
        auto *mpv = deck->client.get();
        if (!value) deck->repeatPause();
        const int sent = mpv_set_property_async(mpv, pauseReply, "pause", MPV_FORMAT_FLAG, &flag);
        result = qMin(result, sent);
        if (sent < 0) continue;
        deck->pause = value ? Deck::Pause::Asked : Deck::Pause::None;
        // The pause itself isn't played. mpv doesn't report that it goes on if the file ends at once.
        if (!value) deck->still.start();
        if (deck == active) pausing = value;
        if (mpv_get_property_async(mpv, pauseReply, "pause", MPV_FORMAT_FLAG) >= 0) ++deck->pauses;
    }
    return result;
}
void Playback::togglePause() {
    if (!loaded || scrubbing || holding) return;
    // The last request counts before mpv confirms it, so two quick presses still toggle twice.
    // Automatic pauses (including EOF) never enter this path.
    bool current = pausedNow();
    // Pausing during a minute timer's fade completes the stop immediately.
    if (!current && sleepFade && !sleepFade->final) return stopForSleep();
    if (current) restoreDecoder();
    // Nothing is left to play where a cut file stops, also after a jump that found nothing and went back there.
    const bool stopped = current && !unproven && cutAt >= 0 && position > cutAt - .05;
    if (atEnd() || completed || stopped) {
        // A loop, or a start waiting for its end, plays again from its start, which keeps it.
        seekTo(abLoop.active() ? abLoop.start() : 0, false, false);
        current = true;
    } else if (current && abLoop.restarts(position)) {
        // Player seeks to the start itself, so its position follows the return at once.
        seekTo(abLoop.start(), false, false);
    }
    if (current && active->outputLost) {
        // The output may be back without any device having changed. Until that's clear, let it play.
        outputSettling.start();
        for (const auto &deck : decks) reopenOutput(*deck);
    }
    const int result = setPaused(!current);
    if (result < 0) { fail(mpv_error_string(result)); return; }
    paused = !current;
    // Its answer is the time mpv stopped at, and saves it.
    if (paused) askForPosition();
    // After a jump mpv can be at the end already, and says nothing about it when it has nothing to play.
    else askIfEnded(*active);
    emit changed();
    emit indicatorRequested(paused ? "pause" : "play", paused ? tr("Paused") : tr("Playing"), -1);
}
void Playback::seek(double seconds) {
    seekTo(seconds, seconds >= position);
}
void Playback::skip(double seconds) {
    if (seconds != 0) seekTo(position + seconds, seconds > 0);
}
bool Playback::seekWaits() const {
    return seekTimeout.isActive() && (seekState == SeekState::Sent || seekState == SeekState::Accepted);
}
int Playback::sendSeek(double target, const std::function<void()> &change) {
    double sought = seekTime(target);
    const auto time = QByteArray::number(sought, 'g', 15);
    const char *args[] = {"seek", time.constData(), "absolute+exact", nullptr};
    // After a track change mpv reads the file again, up to where it was. A seek during that drops the picture's next
    // keyframe, so playback goes on at a later one, or at the end. On a network drive a seek can also return to what
    // mpv read before the change, without the new track. So the first seek after a change starts afresh.
    const char *drop[] = {"drop-buffers", nullptr};
    const bool afresh = active->tracks == Deck::Tracks::Switched;
    // mpv can wait for this thread to draw a picture before it answers, so don't wait for mpv.
    // It takes these requests in order, but a call that waits goes ahead of them.
    std::unique_lock<std::mutex> held;
    if (afresh) {
        // Once the buffers are dropped, mpv would show the next picture it reads, from wherever that is. So it takes this
        // and the seek as one. It then goes through its loop once before it seeks. That can fetch one picture, and mpv
        // needs two before it shows the first.
        held = active->requests->hold(holdReply);
        if (change) {
            change();
            if (betweenRequests) betweenRequests();
        }
        mpv_command_async(handle(), 0, drop);
        active->tracks = Deck::Tracks::Dropped;
        if (betweenRequests) betweenRequests();
    }
    active->repeatPause();
    const auto reply = seekReply | uint64_t(++seekNumber) << seekShift;
    // On its way to the start it was given, or to an earlier seek, mpv holds a seek back until it has shown a picture, for
    // up to 0.3 s. After dropped buffers, that picture can be from anywhere, also when this seek replaces the one they were
    // dropped for. mpv never waits when its time is set.
    const int result = active->tracks == Deck::Tracks::Dropped || active->startGiven
        ? mpv_set_property_async(handle(), reply, "time-pos", MPV_FORMAT_DOUBLE, &sought)
        : mpv_command_async(handle(), reply, args);
    if (result < 0) {
        if (afresh) active->tracks = Deck::Tracks::Switched;
        return result;
    }
    seekState = SeekState::Sent;
    seekTarget = target;
    sentTo = sought;
    return result;
}
void Playback::seekTo(double seconds, bool forward, bool feedback) {
    if (!loaded || !std::isfinite(seconds) || duration <= 0) return;
    backstepAfterRestart = checkingEnd = false;
    clearCompletion();
    const double target = qBound(0., seconds, duration);
    // A scrub is judged once, where it is released.
    if (!scrubbing) abLoop.judge(target);
    // A jump to where the last one is still going adds nothing, unless the tracks have changed since.
    if (!seekTimeout.isActive() || seekTarget != target || active->tracks == Deck::Tracks::Switched) {
        endBlend();
        uncueNext();
        noBlend = false;
        active->equalizer->commit();
        const int result = sendSeek(target);
        if (result < 0) { fail(mpv_error_string(result)); return; }
        silentFrom = target;
        seekTimeout.start();
        if (!unproven) playOn = !pausedNow();
        // The jump before may have found nothing, and mpv pauses at the end.
        else if (playOn) paused = setPaused(false) < 0;
        unproven = true;
        startedAt = qMin(startedAt, target);
        // A minute timer's fade starts over from where the seek lands, so it still fades before the pause.
        // The loop's seek to where playback already is, which keeps its sound, leaves the fade on time.
        if (sleepFade && !sleepFade->final && !keepingSleepFade) fadeForSleep(target);
    }
    // Further skips in the same event turn accumulate from the requested time.
    position = target;
    pausing = false;
    emit changed();
    if (feedback) emit seekRequested(target, forward);
}
double Playback::seekTime(double target) const {
    if (target <= 0) return 0;
    // Sound would start one sample early before the target, so that's only for the end of the file.
    return duration > 0 && target + 1e-6 >= duration ? target - 1e-6 : target + 1e-6;
}
bool Playback::played(double seconds) const {
    if (sentTo > 0 && std::abs(seconds - sentTo) < 1e-8) return false;
    return !active->wentOn || std::abs(seconds - duration) >= .001;
}
void Playback::reach(double seconds) {
    position = reached = seconds;
    active->wentOn = false;
    if (std::exchange(unproven, false)) {
        // mpv can have paused by itself since the jump.
        paused = completed || scrubbing || pausedNow();
        if (sentTo >= 0) openingLanded();
    }
    // The file has grown since.
    if (seconds > cutAt + .5) cutAt = -1;
    if (!endedEarly(seconds, duration)) endMissing = false;
}
void Playback::observePosition(double seconds, bool answer) {
    if (scrubbing || !played(seconds)) return;
    if (seekTimeout.isActive()) {
        if (seekState != SeekState::Landed) return;
        // What mpv reports by itself can be from before the seek, so only its answer to Player counts.
        if (!answer) return askForPosition();
        // A seek lands on the first picture from its target on, which can be far after it. Without one, mpv is at the
        // last picture before it, and the end of the file decides. A paused video doesn't get to its end.
        if (seconds < seekTarget - .5 && !paused) return;
        seekTimeout.stop();
        updateEstimate();
    }
    reach(seconds);
}
void Playback::askForPosition() {
    mpv_get_property_async(handle(), positionReply | uint64_t(seekNumber) << seekShift, "time-pos", MPV_FORMAT_DOUBLE);
}
void Playback::askIfEnded(Deck &deck) {
    mpv_get_property_async(deck.client.get(), endedReply | uint64_t(seekNumber) << seekShift, "eof-reached", MPV_FORMAT_FLAG);
}
void Playback::positionChanged(double seconds, bool answer) {
    if (checkingEnd) {
        if (seekState == SeekState::Landed && played(seconds)) endChecked(!endedEarly(seconds, duration));
        return;
    }
    const bool settling = seekInProgress();
    const double before = position;
    observePosition(seconds, answer);
    if (settling && !seekInProgress() && paused) save();
    // Whoever plays on for this long keeps watching here.
    if (!lookUpFrom || settling || paused || position <= before) return;
    lookUpFrom->watched += qMin(position - before, 1.);
    if (lookUpFrom->watched > enoughToStay) stay();
}
std::optional<double> Playback::readTime() {
    auto *reader = active->reader.get();
    if (seekInProgress() || seekState != SeekState::Landed || !reader) return {};
    // mpv takes requests in order, so the answer comes after a pause it has yet to reach. A plain read would go ahead.
    if (mpv_get_property_async(reader, ++active->reads, "time-pos", MPV_FORMAT_DOUBLE) < 0) return {};
    // mpv can wait about 200 ms for this thread to draw. One that takes longer is stuck, and must not stop Player too.
    const QDeadlineTimer limit(500);
    const mpv_event *event;
    do {
        event = mpv_wait_event(reader, limit.remainingTime() / 1000.);
        if (event->event_id == MPV_EVENT_SHUTDOWN || (event->event_id == MPV_EVENT_NONE && limit.hasExpired())) return {};
    } while (event->event_id != MPV_EVENT_GET_PROPERTY_REPLY || event->reply_userdata != active->reads);
    if (event->error < 0) return {};
    const double time = *static_cast<double *>(static_cast<mpv_event_property *>(event->data)->data);
    if (!played(time)) return {};
    return qBound(0., time, duration);
}
double Playback::exactPosition() {
    const auto time = readTime();
    if (!time) return position;
    // It can be ahead of what mpv has reported. A loop that starts here has to survive a jump that finds nothing.
    reached = *time;
    if (pausing && !completed) {
        reach(*time);
        pausing = false;
    }
    return *time;
}
double Playback::settledPosition() { return pausing && !completed ? exactPosition() : position; }
void Playback::seekAnswered(const mpv_event &event) {
    const auto kind = event.reply_userdata & ((1 << seekShift) - 1);
    // An earlier seek, or one in an earlier file, says nothing about the latest one.
    if (event.reply_userdata >> seekShift != seekNumber || !loaded) return;
    if (kind == endedReply) {
        // Another answer to the same end changes nothing.
        const bool before = active->ended;
        active->ended = event.error >= 0 && *static_cast<int *>(static_cast<mpv_event_property *>(event.data)->data);
        if (active->ended && !before) finishPlayback();
        emit changed();
        return;
    }
    if (kind == positionReply) {
        if (completed) return;
        const bool settled = !seekInProgress();
        // An answer from before the pause isn't where it stopped.
        if (!active->pauses) pausing = false;
        // Without a time, as when the file has just ended, Player's own is saved.
        if (event.error >= 0) positionChanged(*static_cast<double *>(static_cast<mpv_event_property *>(event.data)->data), true);
        // The end came while the slider was still held.
        if (atEnd() && (unproven || !settled)) finishPlayback();
        if (settled && paused) save();
        emit changed();
        return;
    }
    if (event.error >= 0) {
        if (seekState == SeekState::Sent) seekState = SeekState::Accepted;
        return;
    }
    seekState = SeekState::Landed;
    openingLanded();
    seekTimeout.stop();
    resumeIfWaiting();
    updateEstimate();
    askForPosition();
    // The refused seek had a new number, so an answer already on its way was ignored.
    askIfEnded(*active);
    fail(mpv_error_string(event.error));
}
void Playback::updateEstimate() {
    // These files have no picture, so mpv never waits for one here.
    if (estimatedLength) mpv_get_property(handle(), "duration", MPV_FORMAT_DOUBLE, &duration);
}
void Playback::cancelScrubAndSeek() {
    seekTimeout.stop();
    scrubTimer.stop();
    scrubbing = checkingEnd = false;
}
void Playback::beginScrub() {
    if (!loaded || scrubbing) return;
    backstepAfterRestart = checkingEnd = false;
    endBlend();
    const bool current = pausedNow();
    if (setPaused(true) < 0) return;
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
    const bool hold = !resumeAfterScrub;
    const int result = setPaused(hold);
    if (result < 0) { fail(mpv_error_string(result)); return; }
    paused = hold;
    // Where the seek landed didn't count during the drag, and neither did an end there.
    if (seekState == SeekState::Landed) {
        askForPosition();
        if (!hold) askIfEnded(*active);
    }
    save();
    emit changed();
}
void Playback::holdFrame() {
    if (!loaded || scrubbing || holding) return;
    const bool current = pausedNow();
    if (setPaused(true) < 0) return;
    resumeAfterHold = !current;
    paused = holding = true;
    emit changed();
}
void Playback::releaseFrame() {
    if (!holding) return;
    holding = false;
    // Opening the clip editor pauses playback and closes the panel mid-drag.
    const bool hold = !resumeAfterHold || clipEditing;
    const int result = setPaused(hold);
    if (result < 0) { fail(mpv_error_string(result)); return; }
    paused = hold;
    emit changed();
}
void Playback::resetMedia(const QString &opening) {
    left = wayBack(true);
    save(true);
    restoreDecoder();
    decoderSeek = DecoderSeek::No;
    decoderTimeout.stop();
    resumeAfterSeek = false;
    resumeTimeout.stop();
    holding = false;
    emit mediaChanging(opening);
    loudness.leaving(opening);
    findingNext = noBlend = stepping = advanceAfterScan = false;
    // The next file loads without the fade. A minute timer stopping this file has nothing left to stop.
    sleepFade.reset();
    sleepFallback.stop();
    if (sleep.expiring()) sleep.clear();
    sleep.fileChanged();
    cancelScrubAndSeek();
    // Answers for this file must not reach the next one.
    ++seekNumber;
    seekState = SeekState::Landed;
    clearCompletion();
    clearPreview();
    thumbnails.clear();
    scanning.drop();
    restoring.drop();
    adding.drop();
    capturing.drop();
    setLookUp({});
    lowCache = false;
    loaded = hasVideo = paused = pictureHidden = false;
    videoAspect = 0;
    aspectIndex = 0;
    subtitles = true;
    position = duration = audioDelay = subtitleDelay = 0;
    sentTo = reached = cutAt = -1;
    unproven = playOn = endMissing = false;
    file.clear();
    media = {};
    streams.clear();
    title.clear();
    audioTitle.clear();
    audioArtist.clear();
    audioCover.clear();
    error.clear();
    record = {};
    audioKey.clear();
    subtitleKey.clear();
    secondSubtitleKey.clear();
    renderedSubtitleId = -1;
    // mpv drops a file's added tracks when it closes.
    for (auto it = secondCopies.cbegin(); it != secondCopies.cend(); ++it) QFile::remove(it.key());
    secondCopies.clear();
    secondCopyShown.clear();
    // Answers still on their way are for the closed file.
    secondRequests = 0;
    ++secondFile;
    ++trackReads;
    subtitleSpeed = 1;
    audioTracks.clear();
    subtitleTracks.clear();
    undecodable.clear();
    if (!std::exchange(undecodableNotice, {}).isEmpty()) emit outputNoticeChanged();
    requestedStart = -1;
    episode = previousIndex = nextIndex = -1;
    episodes.clear();
    upcoming.clear();
    emit tracksChanged();
    emit folderChanged();
}
void Playback::reveal() {
    if (loaded) history.reveal(QFileInfo(file).absolutePath(), [this] { fail(tr("Cannot open this folder.")); });
}
void Playback::showHistory() {
    choosing.drop();
    leave({}, [this] { closeFile(); });
}
void Playback::leave(const QString &next, const std::function<void()> &go) {
    if (file.isEmpty() || samePath(file, next) || !askToLeave || !askToLeave(go)) return go();
    // Nothing is opening until there's an answer.
    finishOpening();
}
void Playback::closeFile() {
    finishOpening();
    sleep.clear();
    resetMedia();
    loudness.closed();
    useFirstDeck();
    silence(*active);
    texturesTimeout.start();
    emit restoreWindow();
    history.refresh();
    emit changed();
}
void Playback::open(const QString &path) { openAt(path, -1); }
void Playback::lookUp(const QString &path, double seconds) {
    if (loaded && samePath(file, path)) {
        // Whatever else was chosen and still waits for its drive doesn't count any more.
        choosing.drop();
        finishOpening();
        const auto from = wayBack(false);
        // The place to go back to is also the one to continue at next time.
        if (!lookUpFrom) save();
        setLookUp(from);
        seek(seconds);
        if (pausedNow()) togglePause();
        return;
    }
    openAt(path, seconds, [this] { setLookUp(left); });
}
void Playback::goBack() {
    if (!lookUpFrom) return;
    const auto from = *lookUpFrom;
    if (from.file.isEmpty()) return showHistory();
    if (!loaded || file != from.file) return openAt(from.file, from.position);
    setLookUp({});
    // It's still saved from before the look-up.
    seek(from.position);
}
void Playback::stay() {
    if (!lookUpFrom) return;
    setLookUp({});
    if (!loaded) return;
    enterHistory();
    settledPosition();
    save();
}
Playback::LookUp Playback::wayBack(bool leaving) {
    settledPosition();
    // The same place that is saved. A file that is still opening goes back to where it opens.
    auto from = lookUpFrom.value_or(LookUp{file, loaded ? placeToSave(leaving) : openingPlace()});
    if (from.position < 0) from.position = record.position;
    from.watched = 0;
    return from;
}
void Playback::setLookUp(std::optional<LookUp> value) {
    const auto before = lookedFrom();
    lookUpFrom = std::move(value);
    if (lookedFrom() != before) emit lookUpChanged();
}
QVariantMap Playback::lookedFrom() const {
    if (!lookUpFrom) return {};
    if (lookUpFrom->file.isEmpty()) return {{"history", true}};
    return {{"path", lookUpFrom->file}, {"file", QFileInfo(lookUpFrom->file).fileName()}, {"position", lookUpFrom->position}, {"here", lookUpFrom->file == file}};
}
bool Playback::starving() {
    if (opening() || (!loaded && !file.isEmpty())) return true;
    if (!loaded || paused || completed) return false;
    if (seekInProgress()) return true;
    mpv_get_property_async(handle(), cacheReply, "demuxer-cache-duration", MPV_FORMAT_DOUBLE);
    // Near the end there's nothing left to read.
    return lowCache && duration - position > 2;
}
void Playback::openAt(const QString &path, double seconds) { openAt(path, seconds, {}); }
void Playback::openAt(const QString &path, double seconds, const std::function<void()> &opened) {
    find(path, [=](const MediaFile &found) {
        leave(found.path, [=] {
            awaitOpening(path);
            openFound(found, seconds, opened);
        });
    });
}
void Playback::find(const QString &path, const std::function<void(const MediaFile &)> &found) {
    awaitOpening(path);
    choosing.ask([path, volumeAt = history.volumeFinder()] { return MediaFile::read(path, volumeAt); },
                 [=](const MediaFile &media) {
        if (media.path.isEmpty()) {
            finishOpening();
            fail(tr("Cannot open %1").arg(path));
            // Its drive may have been unplugged since History last looked.
            history.recheck(QFileInfo(path).absolutePath());
        } else found(media);
    });
}
void Playback::openFound(const MediaFile &found, double seconds, const std::function<void()> &opened) {
    resetMedia(found.path);
    useFirstDeck();
    requestedStart = std::isfinite(seconds) ? seconds : -1;
    beginFile(found);
    // A sleep deadline can return to History during beginFile's change notification.
    if (file.isEmpty()) return;
    if (ready) load();
    if (opened) opened();
}
void Playback::awaitOpening(const QString &path) {
    // Choosing it again doesn't start over.
    if (path == awaited) return;
    awaited = path;
    awaitedParts = 0;
    openingDelay.start();
    setOpeningName({});
    emit openingStarted();
}
void Playback::finishOpening() {
    // A file can open or close while another one waits for its drive.
    if (opening()) return;
    awaited.clear();
    openingDelay.stop();
    setOpeningName({});
}
void Playback::openingLanded() {
    active->startGiven = false;
    if (std::exchange(pictureHidden, false)) emit frameRequested();
    // Until now there was nothing to see.
    finishOpening();
}
void Playback::setOpeningName(const QString &name) {
    if (openingName == name) return;
    openingName = name;
    emit openingNameChanged();
}
void Playback::beginFile(const MediaFile &found) {
    texturesTimeout.stop();
    media = found;
    file = media.path;
    title = QFileInfo(file).fileName();
    // Leaving the file before has saved its place, and this can be the same one.
    record = store.latest(media.record);
    scanFolder();
    emit changed();
}
void Playback::load() {
    if (const int result = loadInto(*active, file, {}, openingPlace()); result < 0) {
        finishOpening();
        fail(mpv_error_string(result));
    }
}
void Playback::openAnotherTrack(int error) {
    if (loaded || !undecodable.isEmpty()) return giveUp(error);
    restoring.ask([file = file] { return audioStreams(file); }, [this, error](const QList<AudioStream> &found) {
        int id = 0, playable = 0;
        for (const auto &stream : found) {
            ++id;
            if (!stream.starts) undecodable.insert(id);
            else if (!playable) playable = id;
        }
        if (!playable || undecodable.isEmpty() || loadInto(*active, file, {}, openingPlace(), QByteArray::number(playable)) < 0) giveUp(error);
    });
}
void Playback::giveUp(int error) {
    const auto name = QFileInfo(file).fileName();
    closeFile();
    fail(playbackFailure(error, name));
}
int Playback::loadInto(Deck &deck, const QString &path, const QByteArray &options, double start, const QByteArray &audio) {
    // mpv can keep an output from file to file, the null one included.
    reopenOutput(deck);
    deck.selection.clear();
    deck.tracks = Deck::Tracks::Settled;
    deck.startGiven = start > 0;
    // Hold the new file until its selected tracks and timing are restored. Without the start, mpv would show the
    // file's first picture before it hears where to go.
    const auto name = path.toUtf8();
    const auto settings = "pause=yes,aid=" + audio + ",sid=auto,secondary-sid=no,secondary-sub-ass-override=strip,sub-visibility=yes,secondary-sub-visibility=yes,audio-delay=0,sub-delay=0,secondary-sub-delay=0,sub-speed=1," +
        (deck.startGiven ? "start=" + QByteArray::number(start, 'f', 6) + ',' : QByteArray()) + "af=" + options;
    const char *args[] = {"loadfile", name.constData(), "replace", "-1", settings.constData(), nullptr};
    mpv_node reply{};
    const int result = mpv_command_ret(deck.client.get(), args, &reply);
    if (result < 0) return result;
    if (reply.format == MPV_FORMAT_NODE_MAP)
        for (int i = 0; i < reply.u.list->num; ++i)
            if (QByteArray(reply.u.list->keys[i]) == "playlist_entry_id") deck.requested = reply.u.list->values[i].u.int64;
    mpv_free_node_contents(&reply);
    return result;
}
// Whether mpv may only estimate how long the file is, until its demuxer has read to the end.
static bool estimatesLength(mpv_handle *mpv) {
    char *format = mpv_get_property_string(mpv, "file-format");
    const bool result = format && (qstrcmp(format, "mp3") == 0 || qstrcmp(format, "aac") == 0);
    mpv_free(format);
    return result;
}
void Playback::fileLoaded(std::optional<double> blendStart) {
    char *path = mpv_get_property_string(handle(), "path");
    const bool current = path && !file.isEmpty() && samePath(QString::fromUtf8(path), file);
    mpv_free(path);
    if (!current || loaded) return;
    loaded = true;
    endFound = estimatedLength = false;
    unproven = true;
    mpv_get_property(handle(), "duration", MPV_FORMAT_DOUBLE, &duration);
    mpv_get_property(handle(), "video-out-params/aspect", MPV_FORMAT_DOUBLE, &videoAspect);
    demuxerStart = framesPerSecond = 0;
    mpv_get_property(handle(), "demuxer-start-time", MPV_FORMAT_DOUBLE, &demuxerStart);
    mpv_get_property(handle(), "container-fps", MPV_FORMAT_DOUBLE, &framesPerSecond);
    restoreTracks();
    if (hasVideo && rememberAspect) {
        const int index = aspectRatios.indexOf(record.aspectRatio);
        if (index > 0) applyAspect(index);
    }
    const int selected = selectedTrack(audioTracks);
    if (selected < 0 && !audioTracks.isEmpty()) {
        QStringList codecs;
        for (const auto &track : std::as_const(audioTracks)) codecs.append(track.toMap()["codec"].toString());
        undecodableNotice = undecodableAudio(codecs);
        emit outputNoticeChanged();
    }
    // A measured video starts at its level, since the seek below replaces the sound buffered without it.
    const double gain = loudness.opened(file, hasVideo, loudnessStream(selected), media.snapshot);
    if (!blendStart) active->equalizer->setGain(gain);
    const bool equalized = !blendStart && active->equalizer->begin(!audioTracks.isEmpty());
    if (!hasVideo) {
        // MP3s that don't store their length and raw AAC files only have an estimate, which
        // mpv corrects once its demuxer reaches the end. Reading this far ahead finds the end
        // before the crossfade or the sleep timer's fade is placed. Other formats store it.
        estimatedLength = estimatesLength(handle());
        if (estimatedLength) mpv_set_property_string(handle(), "file-local-options/demuxer-readahead-secs", "30");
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
    startedAt = 0;
    // The first estimate can end before the place to start from, and the saved length can be an
    // estimate too. mpv corrects its own once the seek there lands.
    if (const double from = requestedStart >= 0 ? requestedStart : start; estimatedLength && !blendStart && from > 0)
        duration = std::max({duration, record.duration, from});
    if (blendStart) startedAt = position = *blendStart;
    else if (requestedStart >= 0) seekTo(startedAt = requestedStart, false, false);
    else if (start > 0 && duration - start > 5) seekTo(startedAt = start, false, false);
    else {
        // The place mpv was given is no longer in the file.
        pictureHidden = active->startGiven;
        // Replace the audio mpv buffered before the equalizer was added.
        if (equalized || pictureHidden) seekTo(0, false, false);
    }
    emit mediaReady();
    loudness.started();
    updateUpcoming();
    if (lookUpFrom) history.enter(file);
    else enterHistory();
    setPaused(false);
    paused = false;
    silentFrom = position;
    if (active->outputLost) outputSettling.start();
    emit changed();
}
void Playback::enterHistory() {
    history.opened(file, duration, record.bookmarks.size(), navigation.chapterTitle(record.position),
                   !hasVideo, audioTitle, audioArtist, media.volume);
}
double Playback::placeToSave(bool leaving) const {
    // A jump close to the end doesn't make the file watched before mpv has shown or played something there.
    const bool undecided = unproven && !endedEarly(position, duration) && (!leaving || checkingEnd || endMissing);
    return undecided ? reached : position;
}
void Playback::save(bool leaving) {
    if (!loaded) return;
    // Tracks, timing and marks are saved during a look-up too, but not the place.
    if (!lookUpFrom) record.updateProgress(placeToSave(leaving), duration);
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
    updateUpcoming();
}
void Playback::clearCompletion() {
    completed = false;
    if (nextFile.isEmpty()) return;
    nextFile.clear();
    emit completionChanged();
}
bool Playback::startOverShortened() {
    if (!loaded || !estimatedLength || startedAt <= 0) return false;
    int eof = 0;
    if (mpv_get_property(handle(), "eof-reached", MPV_FORMAT_FLAG, &eof) < 0 || !eof) return false;
    updateEstimate();
    if (startedAt <= duration + .5) return false;
    seekTo(0, false, false);
    if (setPaused(false) >= 0) paused = false;
    emit changed();
    return true;
}
void Playback::finishPlayback() {
    if (!loaded || completed || scrubbing || startOverShortened()) return;
    updateEstimate();
    if (!atEnd()) return;
    if (checkingEnd) {
        seekTimeout.stop();
        const auto time = readTime();
        return endChecked(time && !endedEarly(*time, duration));
    }
    if (waitsForPlay()) {
        if (const auto time = unproven ? readTime() : std::nullopt) reach(*time);
        // Without anything at the target, the search below goes on. It finds out where to stay.
        if (!unproven) return waitAtEnd();
    } else if (abLoop.looping() && !sleep.expiring()) {
        // mpv returns to the loop start itself at the end of the file. Should it stop there
        // instead, the loop goes on rather than the file completing. An expired sleep timer
        // stops here instead, since each return would start its fade over.
        seekTo(abLoop.start(), false, false);
        if (setPaused(false) >= 0) paused = false;
        emit changed();
        return;
    }
    const bool jumped = unproven;
    const double target = position;
    cancelScrubAndSeek();
    endBlend();
    dropNext();
    // After a jump past the end of the data, mpv shows the last picture before that, or nothing at all.
    if (unproven) if (const auto time = readTime()) reach(*time);
    // mpv reports the same end when the rest of the file is missing. Then the place stays, and nothing follows.
    // An estimated length can be far too long, so it says nothing about that.
    bool early = !estimatedLength && endedEarly(unproven ? 0 : position + active->stood, duration);
    if (early && !jumped) {
        // The time Player has can be behind.
        reach(exactPosition());
        early = endedEarly(position + active->stood, duration);
    }
    if (early && !unproven) cutAt = position;
    if (early && jumped && !endedEarly(target, duration)) checkEnd(target);
    else endReached(early);
}
void Playback::waitAtEnd() {
    // mpv says it's at the end once it has handed everything over, even if none of it has played yet.
    // On play, Player asks again.
    active->ended = false;
    if (!seekInProgress()) return;
    cancelScrubAndSeek();
    save();
}
void Playback::checkEnd(double target) {
    resumeAfterSeek = false;
    resumeTimeout.stop();
    sendPaused(true);
    checkingEnd = unproven = true;
    position = target;
    active->equalizer->commit();
    // Paused, mpv can give a time a little before the one it was sent to.
    if (sendSeek(earliestEnd(duration) + .5) < 0) return endChecked(false);
    seekTimeout.start();
    emit changed();
}
void Playback::endChecked(bool whole) {
    cancelScrubAndSeek();
    endReached(!whole);
    emit changed();
}
void Playback::endReached(bool early) {
    const bool waits = !early && waitsForPlay();
    endMissing = early;
    if (!early && std::exchange(unproven, false)) openingLanded();
    if (waits) {
        // The file is whole, though nothing is at this very place. mpv looked a little before it, and goes back there.
        reach(position);
        active->equalizer->commit();
        if (sendSeek(position) >= 0) return seekTimeout.start();
        return waitAtEnd();
    }
    if (unproven) {
        // Nothing is at the jump's target, so playback continues where it was before, or from the start if the file
        // opened at a place it no longer has.
        const double back = qMax(0., reached);
        if (std::abs(position - back) > .001) {
            seekTo(back, false, false);
            return save();
        }
        // Nothing is left there either, as when the drive is gone.
        reach(back);
        cutAt = back;
    }
    if (!early && abLoop.pending() && !sleepFade && !sleep.stopsAfterThisFile()) {
        // A start waiting for its end keeps the file open, paused at its end, where L can mark the end.
        // A sleep timer that stops here still does.
        paused = true;
        setPaused(true);
        save();
        emit changed();
        return;
    }
    completed = !early;
    paused = true;
    if (completed) reach(duration);
    setPaused(true);
    // It stopped by itself, at this place.
    if (early) pausing = false;
    // Returning to History saves the file without starting another scan.
    if (!clipEditing && (sleepFade || (early ? sleep.stopsAfterThisFile() : sleep.finishFile()))) return stopForSleep();
    save();
    // Nothing follows while another file that was chosen is still opening, or someone only looks something up.
    if (early || clipEditing || opening() || lookUpFrom) return;
    if (completionPolicy() == "history") closeFile();
    else if (completionPolicy() != "never") {
        advanceAfterScan = true;
        scanFolder();
    }
}
void Playback::respondToNext(bool playNext, bool remember) {
    if (!completed || nextFile.isEmpty()) return;
    const auto path = QFileInfo(file).dir().filePath(nextFile);
    clearCompletion();
    if (remember) setPolicy(!hasVideo, playNext ? "always" : "history");
    if (playNext) open(path);
    else showHistory();
}
bool Playback::filter(Deck &deck, const char *action, const QByteArray &value, bool wait) {
    const char *args[] = {"af", action, value.constData(), nullptr};
    const bool done = (wait ? mpv_command(deck.client.get(), args) : mpv_command_async(deck.client.get(), filterReply, args)) >= 0;
    // mpv reports the edit like a new output device, but keeps the equalizer's levels.
    // Writing them again would drop a few milliseconds. This reply marks the end of the edit.
    if (mpv_get_property_async(deck.client.get(), editReply, "pause", MPV_FORMAT_FLAG) >= 0) ++deck.edits;
    return done;
}
bool Playback::fadeLast(Deck &deck, const char *label, const QByteArray &value, bool wait) {
    // mpv replaces a labelled filter where it stands, which can be before an equalizer added since.
    filter(deck, "remove", label, wait);
    return filter(deck, "add", value, wait);
}
void Playback::silence(Deck &deck) {
    const char *args[] = {"stop", nullptr};
    mpv_command(deck.client.get(), args);
    deck.equalizer->end();
}
void Playback::useFirstDeck() {
    dropNext();
    endBlend();
    if (active != decks.front().get()) silence(*active);
    active = decks.front().get();
    active->equalizer->end();
}
void Playback::setEqualizer(const AudioEqualizer::Sound &value) {
    if (sound == value) return;
    sound = value;
    for (const auto &deck : decks) deck->equalizer->setSound(sound);
    uncueNext();
    // An equalizer installed now goes after the playing fades, where its limiter can't keep
    // the two tracks together below full level.
    protectBlend(true);
    placeSleepFade();
}
void Playback::setCrossfade(int seconds) {
    seconds = qBound(0, seconds, 12);
    if (seconds == crossfade) return;
    crossfade = seconds;
    // The fade out made for the old length would otherwise keep running until the new one is near.
    if (!crossfade) dropNext();
    else uncueNext();
}
void Playback::prepareNext(const QString &path) {
    following.ask([path, volumeAt = history.volumeFinder()] { return MediaFile::read(path, volumeAt); },
                  [this](const MediaFile &found) {
        if (found.path.isEmpty()) { noBlend = true; return; }
        Deck *silent = nullptr;
        for (const auto &deck : decks)
            if (deck.get() != active && deck.get() != outgoing) silent = deck.get();
        // Short tracks need a third player, while two are still heard.
        if (!silent) silent = addDeck();
        if (!silent) { noBlend = true; return; }
        next = Next{silent, found};
        // The playing track keeps going and reports nothing. Playing on finds what follows then.
        if (loadInto(*silent, found.path, ",vid=no") < 0) { dropNext(); noBlend = true; }
    });
}
void Playback::nextLoaded() {
    auto *mpv = next->deck->client.get();
    const auto &saved = next->file.record;
    mpv_node list{};
    Tracks found;
    if (mpv_get_property(mpv, "track-list", MPV_FORMAT_NODE, &list) >= 0) {
        found = listTracks(list);
        mpv_free_node_contents(&list);
    }
    // Suffixes such as .ogg can hide a video, which only the first player can show.
    if (found.video) { dropNext(); noBlend = true; return; }
    const int id = TrackPreferences::preferred(true, decodable(found.audio), saved.audioKey);
    for (const auto &track : std::as_const(found.audio)) {
        const auto fields = track.toMap();
        if (id < 0 ? !fields["selected"].toBool() : fields["trackId"].toInt() != id) continue;
        if (id >= 0) mpv_set_property_string(mpv, "aid", QByteArray::number(id).constData());
        double delay = saved.delay(true, fields["key"].toString());
        mpv_set_property(mpv, "audio-delay", MPV_FORMAT_DOUBLE, &delay);
    }
    next->deck->equalizer->begin(true);
    mpv_get_property(mpv, "duration", MPV_FORMAT_DOUBLE, &next->duration);
    const double start = saved.resumePosition();
    if (start > 0 && estimatesLength(mpv)) next->duration = qMax(next->duration, saved.duration);
    next->start = start > 0 && next->duration - start > 5 ? start : 0;
    next->loaded = true;
}
void Playback::cueNext(double left) {
    uncueNext();
    const double length = Crossfade::length(crossfade, duration - startedAt, next->duration - next->start, left - next->margin);
    next->length = length;
    next->ending = duration;
    next->setting = crossfade;
    next->linear = Crossfade::linear(level, sound.levels);
    const auto time = QByteArray::number(next->start, 'g', 15);
    // Without this seek, sound that mpv buffered before the fade would play at full level.
    const char *seek[] = {"seek", time.constData(), "absolute+exact", nullptr};
    if (length > 0) next->deck->equalizer->commit();
    if (length <= 0 || !fadeLast(*next->deck, "@fadein", Crossfade::fadeIn(next->start, length, next->linear)) ||
        mpv_command(next->deck->client.get(), seek) < 0) {
        dropNext();
        noBlend = true;
        return;
    }
    next->cueing = true;
}
void Playback::uncueNext() {
    if (!next) return;
    if (next->fading) filter(*active, "remove", "@fadeout");
    following.drop();
    next->cueing = next->sought = next->cued = next->fading = false;
}
void Playback::dropNext() {
    following.drop();
    if (!next) return;
    uncueNext();
    silence(*next->deck);
    next.reset();
}
// An estimated length is final once mpv's demuxer has read to the end. It stays final
// when a seek or a track change makes the demuxer read again.
bool Playback::endKnown() {
    if (!estimatedLength || endFound) return true;
    mpv_node state;
    // Without the cache state, rely on the length mpv reports, as before.
    if (mpv_get_property(active->client.get(), "demuxer-cache-state", MPV_FORMAT_NODE, &state) < 0) return endFound = true;
    std::optional<bool> reached;
    if (state.format == MPV_FORMAT_NODE_MAP)
        for (int i = 0; i < state.u.list->num; ++i)
            if (QByteArray(state.u.list->keys[i]) == "eof" && state.u.list->values[i].format == MPV_FORMAT_FLAG)
                reached = state.u.list->values[i].u.flag;
    mpv_free_node_contents(&state);
    return endFound = reached.value_or(true);
}
bool Playback::blendHeld() const {
    // Previous and Next wait for the folder. Don't start another track meanwhile.
    return stepping || paused || scrubbing || holding || seekInProgress() || unproven || duration <= 0;
}
void Playback::updateBlend() {
    if (!loaded || hasVideo || completed) return;
    // mpv reports the end of a track before its last sound is heard. Ending the blend
    // then would also skip the end of the fade in, which clicks.
    if (outgoing && !seekInProgress() && position >= blendEnd) endBlend();
    // The sleep timer's last file, or its fade, never blends into another track, and another
    // track would end the loop, or a mark waiting for its end.
    if (!crossfade || completionPolicy() != "always" || clipEditing || sleepFade || sleep.stopsAfterThisFile() || abLoop.active() || opening()) { dropNext(); return; }
    if (blendHeld()) return;
    constexpr double lead = 10;
    const double left = duration - position;
    const double longest = qMin(double(crossfade), (duration - startedAt) / 2);
    if (left > longest + lead) {
        // A seek can leave the end far away again.
        if (left > longest + lead + 5) dropNext();
        // Slow cues doubled the margin for the end that was near. Start over for this one.
        else if (next) next->margin = Next{}.margin;
        return;
    }
    if (!next) {
        if (!noBlend && !findingNext && !following.waiting()) { findingNext = true; scanFolder(); }
        return;
    }
    if (!next->loaded || (next->cueing && !next->cued)) return;
    // The fades need the real end, not an estimate that mpv corrects later.
    if (!endKnown()) return;
    // Its drive takes too long to say whether the file is still there. Playing on finds what follows then.
    if (following.waiting() && left < next->length - .5) { dropNext(); noBlend = true; return; }
    // A correction to the duration or a late start needs other fades.
    if (!next->cued || next->setting != crossfade || std::abs(next->ending - duration) > .1 || left < next->length - .5) {
        cueNext(left);
        return;
    }
    if (!next->fading) {
        // Fade out only once something can replace this track. Part of it has already left
        // for the output, so a fade that starts too soon would jump.
        if (left < next->length + .4) {
            next->margin *= 2;
            cueNext(left);
            return;
        }
        next->fading = fadeLast(*active, "@fadeout", Crossfade::fadeOut(duration - next->length, next->length, next->linear));
        if (!next->fading) { dropNext(); noBlend = true; }
        return;
    }
    if (left > next->length || following.waiting()) return;
    // The file can disappear while it waits, so this is asked last. Playing on finds what follows then.
    following.ask([path = next->file.path] { return QFileInfo(path).isReadable(); }, [this](bool there) {
        if (!there) { dropNext(); noBlend = true; }
        // It's asked again if playback was held or moved back before a late answer.
        else if (!blendHeld() && duration - position <= next->length) startBlend();
    });
}
void Playback::startBlend() {
    const Next incoming = *std::exchange(next, std::nullopt);
    endBlend();
    int hold = 0;
    mpv_set_property(incoming.deck->client.get(), "pause", MPV_FORMAT_FLAG, &hold);
    incoming.deck->pause = Deck::Pause::None;
    // The rest of the track is still heard, so it counts as finished.
    reach(duration);
    sleep.finishFile();
    // Panels clean up through handle(), so change players after this.
    resetMedia(incoming.file.path);
    outgoing = std::exchange(active, incoming.deck);
    blendEnd = incoming.start + incoming.length + .1;
    blend = Blend{incoming.ending - incoming.length, incoming.start, incoming.length, incoming.linear};
    beginFile(incoming.file);
    fileLoaded(incoming.start);
}
void Playback::endBlend() {
    blend.reset();
    if (!outgoing) return;
    silence(*std::exchange(outgoing, nullptr));
    // A fade in would silence everything before its start after a seek.
    filter(*active, "remove", "@fadein");
}
void Playback::protectBlend(bool reorder) {
    if (!outgoing || !blend) return;
    // Equal-power fades at a high volume or with a boost add up to more than full level.
    const bool linear = blend->linear || Crossfade::linear(level, sound.levels);
    if (linear == blend->linear && !reorder) return;
    blend->linear = linear;
    fadeLast(*outgoing, "@fadeout", Crossfade::fadeOut(blend->fadeOutStart, blend->length, linear));
    fadeLast(*active, "@fadein", Crossfade::fadeIn(blend->fadeInStart, blend->length, linear));
}
QString Playback::outputNotice() const {
    if (!undecodableNotice.isEmpty()) return undecodableNotice;
    if (!loaded || !outputMissing || noticeDismissed) return {};
    return audioOnly() ? tr("Paused because there’s no sound output. Connect speakers or headphones, then press play.")
                       : tr("There’s no sound output. The sound comes back when you connect speakers or headphones.");
}
void Playback::dismissOutputNotice() {
    if (undecodableNotice.isEmpty()) noticeDismissed = true;
    undecodableNotice.clear();
    emit outputNoticeChanged();
}
void Playback::askForOutput(Deck &deck) {
    // Where the sound stops, should this turn out to be a loss.
    if (&deck == active && !deck.outputLost) silentFrom = position;
    for (const char *name : {"ao", "audio-out-params/format", "current-ao"}) mpv_get_property_async(deck.client.get(), outputReply, name, MPV_FORMAT_STRING);
}
void Playback::outputChanged(Deck &deck, const mpv_event &event) {
    const auto *property = static_cast<mpv_event_property *>(event.data);
    const QByteArray output(event.error < 0 || property->format != MPV_FORMAT_STRING ? "" : *static_cast<char **>(property->data));
    if (qstrcmp(property->name, "ao") == 0) {
        // Headless runs ask for the null output.
        deck.wantsNull = output == "null";
        return;
    }
    if (qstrcmp(property->name, "audio-out-params/format") == 0) {
        deck.equalizer->setFormat(output);
        return;
    }
    // mpv has no output for a moment whenever it changes, and none for a file without sound.
    if (output.isEmpty()) return;
    auto *mpv = deck.client.get();
    const bool lost = output == "null" && !deck.wantsNull;
    if (lost == deck.outputLost) return;
    deck.outputLost = lost;
    // The new output starts without the sound buffered since the cue.
    if (next && next->deck == &deck) uncueNext();
    // Watch the devices only while one is needed, so others can come and go unnoticed.
    if (lost) mpv_observe_property(mpv, devicesReply, "audio-device-list", MPV_FORMAT_NODE);
    else mpv_unobserve_property(mpv, devicesReply);
    if (&deck != active) return;
    if (lost) {
        outputSettling.start();
    } else {
        outputSettling.stop();
        noticeDismissed = false;
        // Continue where the sound stopped. A song would otherwise skip what mpv had buffered.
        if (loaded && audioOnly() && !completed && !scrubbing) seekTo(silentFrom, false, false);
    }
}
void Playback::reopenOutput(Deck &deck) {
    if (!deck.outputLost) return;
    const char *args[] = {"ao-reload", nullptr};
    mpv_command_async(deck.client.get(), 0, args);
}
void Playback::updateOutput() {
    // A track that isn't selected, such as one mpv can't decode, is silent for another reason.
    const bool missing = loaded && active->outputLost && !audioKey.isEmpty() && (outputMissing || !outputSettling.isActive());
    // Nobody wants to miss part of a song or an audiobook. A video still has its picture.
    if (missing && !outputSettling.isActive() && audioOnly() && !paused && !scrubbing && !holding) {
        // A minute timer's fade ends in a pause anyway.
        if (sleepFade && !sleepFade->final) return stopForSleep();
        seekTo(silentFrom, false, false);
        if (setPaused(true) >= 0) paused = true;
        save();
        emit changed();
        // A pause nobody asked for always says why.
        if (std::exchange(noticeDismissed, false)) emit outputNoticeChanged();
    }
    if (missing == outputMissing) return;
    outputMissing = missing;
    emit outputNoticeChanged();
}
void Playback::handleOther(Deck &deck, const mpv_event &event) {
    const bool preparing = next && next->deck == &deck;
    if (event.event_id == MPV_EVENT_FILE_LOADED) {
        if (preparing && deck.started == deck.requested) nextLoaded();
    } else if (event.event_id == MPV_EVENT_SEEK) {
        if (preparing && next->cueing) next->sought = true;
    } else if (event.event_id == MPV_EVENT_PLAYBACK_RESTART) {
        // The load's own restart, or one from an earlier cue, can come after the seek was
        // sent. Only a restart after the seek began has the faded sound in its buffer.
        int seeking = 1;
        if (preparing && next->cueing && next->sought &&
            mpv_get_property(deck.client.get(), "seeking", MPV_FORMAT_FLAG, &seeking) >= 0 && !seeking)
            next->cued = true;
    } else if (event.event_id == MPV_EVENT_END_FILE) {
        const auto *end = static_cast<mpv_event_end_file *>(event.data);
        if (&deck == outgoing) endBlend();
        // Let this track play to its end. Player then reports the problem as usual.
        else if (preparing && end->reason == MPV_END_FILE_REASON_ERROR && end->playlist_entry_id == deck.requested) {
            dropNext();
            noBlend = true;
        }
    } else if (preparing && event.event_id == MPV_EVENT_PROPERTY_CHANGE && QByteArray(static_cast<mpv_event_property *>(event.data)->name) == "eof-reached") {
        // A damaged file can open and then have nothing to play.
        int ended = 0;
        if (next->loaded && mpv_get_property(deck.client.get(), "eof-reached", MPV_FORMAT_FLAG, &ended) >= 0 && ended) {
            dropNext();
            noBlend = true;
        }
    }
}
void Playback::drain() {
    bool dirty = false;
    // Handling an event can add a player or change the active one.
    for (size_t i = 0; i < decks.size(); ++i) for (auto &deck = *decks[i];;) {
        mpv_event *event = mpv_wait_event(deck.client.get(), 0);
        if (event->event_id == MPV_EVENT_NONE) break;
        if (event->event_id == MPV_EVENT_LOG_MESSAGE) {
            if (shotsToTake && QByteArray(static_cast<mpv_event_log_message *>(event->data)->text).startsWith("Starting screenshot")) {
                --shotsToTake;
                screenshotTaken();
            }
            continue;
        }
        if (event->event_id == MPV_EVENT_SET_PROPERTY_REPLY && event->reply_userdata == textScaleReply) {
            if (!plainTextScale && std::exchange(pictureHeld, false)) emit frameRequested();
            continue;
        }
        if (event->event_id == MPV_EVENT_COMMAND_REPLY && event->reply_userdata == screenshotReply) {
            // Also when mpv didn't say that it had the picture.
            shotsToTake = qMin(shotsToTake, --shotsToSave);
            screenshotTaken();
            if (event->error < 0) fail(tr("Couldn’t save the screenshot. Check the folder in Settings → Video."));
            else emit indicatorRequested("camera", tr("Screenshot saved"), -1);
            continue;
        }
        if ((event->event_id == MPV_EVENT_COMMAND_REPLY || event->event_id == MPV_EVENT_SET_PROPERTY_REPLY) &&
            (event->reply_userdata & ((1 << seekShift) - 1)) == secondReply) {
            // A list read after every answer has every change in it. Answers for a closed file count for nothing.
            if (event->reply_userdata >> seekShift == secondFile && secondRequests > 0 && --secondRequests == 0 && loaded)
                requestTracks();
            continue;
        }
        if (event->event_id == MPV_EVENT_GET_PROPERTY_REPLY && (event->reply_userdata & ((1 << seekShift) - 1)) == trackListReply) {
            const auto *list = static_cast<mpv_event_property *>(event->data);
            if (event->reply_userdata >> seekShift == trackReads && loaded && event->error >= 0 && list->format == MPV_FORMAT_NODE)
                readTracks(*static_cast<mpv_node *>(list->data));
            continue;
        }
        if (event->event_id == MPV_EVENT_SET_PROPERTY_REPLY && event->reply_userdata == texturesReply) {
            emit frameRequested();
            continue;
        }
        if (event->event_id == MPV_EVENT_START_FILE) {
            deck.started = static_cast<mpv_event_start_file *>(event->data)->playlist_entry_id;
            deck.ended = deck.wentOn = false;
            deck.stood = 0;
        }
        if (event->event_id == MPV_EVENT_GET_PROPERTY_REPLY && event->reply_userdata == editReply) --deck.edits;
        if (event->event_id == MPV_EVENT_GET_PROPERTY_REPLY && event->reply_userdata == cacheReply) {
            // Normally about a second is there. Not every file says.
            if (&deck == active) lowCache = event->error >= 0 && *static_cast<double *>(static_cast<mpv_event_property *>(event->data)->data) < .4;
            continue;
        }
        if (event->event_id == MPV_EVENT_AUDIO_RECONFIG && !deck.edits) deck.equalizer->outputChanged();
        if (event->event_id == MPV_EVENT_AUDIO_RECONFIG) askForOutput(deck);
        if (event->event_id == MPV_EVENT_GET_PROPERTY_REPLY && event->reply_userdata == outputReply) {
            outputChanged(deck, *event);
            continue;
        }
        if (event->event_id == MPV_EVENT_GET_PROPERTY_REPLY && event->reply_userdata == AudioEqualizer::layoutReply) {
            deck.equalizer->answered(*event);
            continue;
        }
        if (event->event_id == MPV_EVENT_PROPERTY_CHANGE && event->reply_userdata == devicesReply) {
            devicesSettling.start();
            continue;
        }
        if (event->event_id == MPV_EVENT_PLAYBACK_RESTART) deck.showed(speed());
        if (event->event_id == MPV_EVENT_SEEK) {
            // This can be a seek of mpv's own, as for another decoder.
            deck.repeatPause();
            // mpv only reports a change, so an end that a seek reaches again could go unnoticed.
            deck.ended = false;
            mpv_unobserve_property(deck.client.get(), endReply);
            mpv_observe_property(deck.client.get(), endReply, "eof-reached", MPV_FORMAT_FLAG);
        }
        const bool pauseAnswered = event->event_id == MPV_EVENT_GET_PROPERTY_REPLY &&
            (event->reply_userdata == pauseReply || event->reply_userdata == pauseChangedReply);
        if (event->event_id == MPV_EVENT_PROPERTY_CHANGE || pauseAnswered) {
            const auto *p = static_cast<mpv_event_property *>(event->data);
            const bool known = event->error >= 0 && p->format == MPV_FORMAT_FLAG;
            if (event->reply_userdata == pauseReply) --deck.pauses;
            if (qstrcmp(p->name, "eof-reached") == 0) {
                deck.ended = false;
                // A report can be out of date, as when another file has loaded since. Ask before acting on it.
                if (known && *static_cast<int *>(p->data)) {
                    deck.stood = deck.still.isValid() ? deck.still.elapsed() / 1000. * deck.stillSpeed : 0;
                    askIfEnded(deck);
                }
            }
            if (qstrcmp(p->name, "time-pos") == 0) deck.showed(speed());
            // mpv only reports that it may have changed, so ask.
            if (qstrcmp(p->name, "pause") == 0 && !pauseAnswered) mpv_get_property_async(deck.client.get(), pauseChangedReply, "pause", MPV_FORMAT_FLAG);
            // Until mpv has answered every request, it can still say what it did before them. By itself it only pauses.
            // While it plays to show the next frame, Player still counts as paused.
            if (pauseAnswered && known && !deck.pauses && !deck.paused() && *static_cast<int *>(p->data)) {
                deck.pause = Deck::Pause::Own;
                // At the end of the file, mpv doesn't say so again if it did before.
                if (&deck == active) askIfEnded(deck);
            }
        }
        if (&deck != active) {
            handleOther(deck, *event);
            continue;
        }
        if (loaded && pauseAnswered && !deck.pauses) {
            paused = completed || scrubbing || pausedNow();
            dirty = true;
        }
        const auto kind = event->reply_userdata & ((1 << seekShift) - 1);
        if (kind == seekReply || kind == positionReply || kind == endedReply) {
            seekAnswered(*event);
            continue;
        }
        if (event->event_id == MPV_EVENT_SEEK && seekState == SeekState::Accepted) {
            seekState = SeekState::Started;
            deck.wentOn = false;
            if (deck.tracks == Deck::Tracks::Dropped) deck.tracks = Deck::Tracks::Settled;
            resumeIfWaiting();
        } else if (event->event_id == MPV_EVENT_SEEK && seekState != SeekState::Sent) {
            // Player didn't ask for this one. A time other than the length shows that mpv had another reason.
            deck.wentOn = true;
        }
        if (event->event_id == MPV_EVENT_PLAYBACK_RESTART && seekState == SeekState::Started) {
            seekState = SeekState::Landed;
            askForPosition();
            landingTimer.start();
            emit subtitleLineChanged();
        }
        // After a jump to the place where the file opens, reach() decides that.
        if (event->event_id == MPV_EVENT_PLAYBACK_RESTART && loaded && seekState == SeekState::Landed && (!unproven || sentTo < 0)) openingLanded();
        // A seek Player didn't send rebuilds the filters as they were last written. When another seek
        // is on its way, its own restart follows.
        if (event->event_id == MPV_EVENT_PLAYBACK_RESTART && seekState == SeekState::Landed) deck.equalizer->rebuilt();
        if (event->event_id == MPV_EVENT_PLAYBACK_RESTART && backstepAfterRestart && seekState == SeekState::Landed)
            mpv_get_property_async(handle(), backstepReply, "seeking", MPV_FORMAT_FLAG);
        if (event->event_id == MPV_EVENT_GET_PROPERTY_REPLY && event->reply_userdata == backstepReply && backstepAfterRestart &&
            seekState == SeekState::Landed && event->error >= 0 && !*static_cast<int *>(static_cast<mpv_event_property *>(event->data)->data)) {
            backstepAfterRestart = false;
            if (loaded && paused) stepFrame(true);
        }
        if (event->event_id == MPV_EVENT_PLAYBACK_RESTART && decoderSeek == DecoderSeek::Started) askForSeeking();
        // mpv doesn't report the end when a file opens there.
        if (event->event_id == MPV_EVENT_PLAYBACK_RESTART) startOverShortened();
        if (event->event_id == MPV_EVENT_GET_PROPERTY_REPLY && event->reply_userdata == decoderReply) {
            const bool changed = qstrcmp(static_cast<mpv_event_property *>(event->data)->name, "hwdec") == 0;
            if (changed && decoderSeek == DecoderSeek::Requested) decoderSeek = DecoderSeek::Started;
            else if (!changed && decoderSeek == DecoderSeek::Started) decoderSettled(*event);
        }
        if (event->event_id == MPV_EVENT_FILE_LOADED) {
            // A player that was preparing the next track can become active with its load still queued.
            if (deck.started == deck.requested) fileLoaded();
        } else if (event->event_id == MPV_EVENT_END_FILE) {
            auto *end = static_cast<mpv_event_end_file *>(event->data);
            if (end->reason == MPV_END_FILE_REASON_ERROR && end->playlist_entry_id == deck.requested) {
                if (end->error == MPV_ERROR_NOTHING_TO_PLAY) openAnotherTrack(end->error);
                else giveUp(end->error);
            }
        } else if (event->event_id == MPV_EVENT_SET_PROPERTY_REPLY && event->reply_userdata == pauseReply && event->error < 0) {
            fail(mpv_error_string(event->error));
        } else if (event->event_id == MPV_EVENT_COMMAND_REPLY && event->reply_userdata != filterReply &&
                   event->reply_userdata != holdReply && event->error < 0) {
            fail(mpv_error_string(event->error));
        } else if (loaded && event->event_id == MPV_EVENT_PROPERTY_CHANGE) {
            auto *p = static_cast<mpv_event_property *>(event->data);
            const QByteArray name(p->name);
            // A line appearing or leaving the screen, including none at all.
            if (name == "sub-start") {
                emit subtitleLineChanged();
                continue;
            }
            if (!p->data) continue;
            if (name == "track-list") {
                refreshTracks();
                continue;
            }
            if (name == "audio-delay") audioDelay = *static_cast<double *>(p->data);
            if (name == "sub-delay" && renderedSubtitleId < 0) subtitleDelay = *static_cast<double *>(p->data);
            if (name == "sub-speed" && subtitleSpeed != *static_cast<double *>(p->data)) {
                subtitleSpeed = *static_cast<double *>(p->data);
                emit subtitleSpeedChanged();
            }
            if (name == "time-pos" && !completed) positionChanged(*static_cast<double *>(p->data));
            // An estimate can be too short for a seek that is still underway.
            if (name == "duration" && !(estimatedLength && seekTimeout.isActive())) duration = *static_cast<double *>(p->data);
            if (name == "video-out-params/aspect") {
                videoAspect = *static_cast<double *>(p->data);
                emit videoAspectChanged();
            }
            if (name == "sub-visibility") {
                subtitles = *static_cast<int *>(p->data);
                // Hiding subtitles hides both lines.
                mpv_set_property_async(deck.client.get(), 0, "secondary-sub-visibility", MPV_FORMAT_FLAG, p->data);
                emit subtitleLineChanged();
            }
            dirty = true;
        }
    }
    updateOutput();
    // Playback may have paused or resumed.
    raiseVolume();
    // This waits for mpv, so it can't run during a seek. Only the open file can have a picture.
    for (const auto &deck : decks)
        if (deck.get() != active || (seekState == SeekState::Landed && decoderSeek == DecoderSeek::No)) deck->equalizer->settle();
    updateBlend();
    updateSleep();
    if (loaded && nearLoopEnd()) commitEqualizer();
    if (dirty) emit changed();
}
void Playback::updateSleep() {
    sleep.setPlaying(loaded && !paused);
    sleep.setTimeLeft(loaded && duration > 0 && !completed ? (duration - position) / speed() * 1000 : -1);
    if (!loaded || completed) return;
    if (sleepFade && !sleepFade->final) {
        if (!seekInProgress() && position >= sleepFade->end) stopForSleep();
        return;
    }
    // The last file fades out by its own time, so a seek back plays at full level until the fade.
    if (!sleep.stopsAfterThisFile() || duration <= 0 || (sleepFade && std::abs(sleepFade->end - duration) < .1)) return;
    // Placed by an estimated end, the fade would silence the rest of the file.
    if (!endKnown()) return;
    const double length = qMin(5., duration / 2);
    sleepFade = SleepFade{true, duration, {{active, Crossfade::sleepOut(duration - length, length)}}};
    placeSleepFade();
}
void Playback::sleepExpired() {
    if (!loaded || paused || completed) return stopForSleep();
    fadeForSleep(exactPosition());
    dropNext();
}
void Playback::fadeForSleep(double from) {
    constexpr double length = 5;
    // Fade every track that is heard, so a blend fades out too. Each one fades by its own time.
    sleepFade = SleepFade{false, from + length, {{active, Crossfade::sleepOut(from, length)}}};
    if (outgoing) {
        double time = 0;
        mpv_get_property(outgoing->client.get(), "time-pos", MPV_FORMAT_DOUBLE, &time);
        sleepFade->filters.append({outgoing, Crossfade::sleepOut(time, length)});
    }
    placeSleepFade();
    sleepFallback.start(int((length / speed() + 2) * 1000));
}
void Playback::placeSleepFade() {
    // Last in the chain, after an equalizer added since and after a blend's own fades.
    if (sleepFade) for (const auto &[deck, value] : std::as_const(sleepFade->filters)) fadeLast(*deck, "@sleepfade", value, false);
}
void Playback::removeSleepFade() {
    sleepFallback.stop();
    if (!sleepFade) return;
    const auto placed = std::exchange(sleepFade, std::nullopt)->filters;
    for (const auto &[deck, value] : placed) filter(*deck, "remove", "@sleepfade", false);
}
void Playback::stopForSleep() {
    // Capture the end of the fade before closing the file saves progress and stops both decks.
    if (loaded && !paused) {
        setPaused(true);
        settledPosition();
    }
    choosing.drop();
    closeFile();
    emit indicatorRequested("sleep", tr("Sleep timer ended"), -1);
}
void Playback::requestPreview(double seconds) {
    if (!loaded || !hasVideo || duration <= 0 || !std::isfinite(seconds)) return;
    const qint64 next = qRound64(qBound(0., seconds, duration) * 1000000.);
    if (next == desiredUsec && (next == previewUsec || decoder)) return;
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
    MediaExtraction::stop(decoder);
    previewUsec = -1;
    preview.clear();
    emit previewChanged();
}
void Playback::startPreview(bool draft) {
    if (desiredUsec < 0 || decoder) return;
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
    MediaExtraction::run(this, decoder, "ffmpeg", args, [this](const QByteArray &data) { decoded(data); });
}
void Playback::decoded(const QByteArray &data) {
    if (const auto image = QImage::fromData(data); decodingFile == file && !image.isNull()) {
        if (!decodingDraft) thumbnails.insert(decodingUsec, new QImage(image));
        // Show intermediate frames during continuous motion. Never replace a cache hit
        // at the pointer with an older in-flight result.
        if (previewUsec != desiredUsec || previewApproximate) showPreview(decodingUsec, image, decodingDraft);
    }
    if (previewUsec == desiredUsec && !previewApproximate) return;
    if (decodingFile != file || decodingUsec != desiredUsec) startPreview(refine.isActive());
    else if (decodingDraft && !refine.isActive()) startPreview(false);
}
