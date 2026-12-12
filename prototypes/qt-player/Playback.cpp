#include "Playback.h"
#include <QCryptographicHash>
#include <QCollator>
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

Playback::Playback(PreviewImages *provider, bool headless) : images(provider) {
    client.reset(mpv_create());
    if (!client) qFatal("Cannot create libmpv");
    for (const auto &[name, value] : {std::pair{"vo", "libmpv"}, {"hwdec", "auto-safe"},
            {"keep-open", "yes"}, {"load-scripts", "no"}, {"ytdl", "no"},
            {"config", "no"}, {"sub-auto", "fuzzy"}, {"video-timing-offset", "0"}})
        mpv_set_option_string(handle(), name, value);
    if (headless) mpv_set_option_string(handle(), "ao", "null");
    QSettings settings;
    level = qBound(0, settings.value("volume", 80).toInt(), 100);
    unmuted = level ? level : qBound(1, settings.value("unmuted", 80).toInt(), 100);
    mpv_set_option_string(handle(), "volume", QByteArray::number(level).constData());
    if (mpv_initialize(handle()) < 0) qFatal("Cannot initialize libmpv");
    mpv_observe_property(handle(), 0, "time-pos", MPV_FORMAT_DOUBLE);
    mpv_observe_property(handle(), 0, "duration", MPV_FORMAT_DOUBLE);
    mpv_observe_property(handle(), 0, "pause", MPV_FORMAT_FLAG);
    mpv_observe_property(handle(), 0, "sub-visibility", MPV_FORMAT_FLAG);
    mpv_observe_property(handle(), 0, "track-list", MPV_FORMAT_NODE);
    mpv_observe_property(handle(), 0, "audio-delay", MPV_FORMAT_DOUBLE);
    mpv_observe_property(handle(), 0, "sub-delay", MPV_FORMAT_DOUBLE);
    mpv_set_wakeup_callback(handle(), [](void *ctx) {
        auto *self = static_cast<Playback *>(ctx);
        QMetaObject::invokeMethod(self, &Playback::drain, Qt::QueuedConnection);
    }, this);
    connect(&decoder, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        const auto data = decoder.readAllStandardOutput();
        if (desiredSecond < 0) return;
        if (decodingFile == file && status == QProcess::NormalExit && code == 0) {
            const QImage image = QImage::fromData(data);
            if (!image.isNull()) {
                thumbnails.insert(decodingSecond, new QImage(image));
                // Show intermediate frames during continuous motion. Never replace a cache hit
                // at the pointer with an older in-flight result.
                if (previewSecond != desiredSecond) showPreview(decodingSecond, image);
            }
        }
        if (desiredSecond != previewSecond && (decodingFile != file || decodingSecond != desiredSecond))
            startPreview();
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
void Playback::rendererReady() {
    if (ready) return;
    ready = true;
    if (!file.isEmpty()) load();
}
void Playback::chooseFile() {
    const QString path = QFileDialog::getOpenFileName(nullptr, tr("Open media"));
    if (!path.isEmpty()) open(path);
}
void Playback::chooseSubtitles() {
    const QString path = QFileDialog::getOpenFileName(nullptr, tr("Open subtitles"), {}, tr("Subtitles (*.srt *.ass *.ssa *.vtt)"));
    if (!path.isEmpty()) addSubtitles(path);
}
void Playback::openDroppedFile(const QUrl &url) {
    if (!url.isLocalFile()) return;
    const QString path = url.toLocalFile();
    const QFileInfo info(path);
    if (!info.isFile()) return;
    const QStringList subtitleTypes{"srt", "ass", "ssa", "vtt"};
    if (subtitleTypes.contains(info.suffix().toLower())) {
        if (loaded) addSubtitles(path);
        return;
    }
    open(path);
}
void Playback::addSubtitles(const QString &path) {
    command({"sub-add", path, "select"});
    command({"set", "sub-visibility", "yes"});
}
void Playback::setVolume(int value) {
    value = qBound(0, value, 100);
    if (loaded) emit indicatorRequested(value ? "volume" : "muted",
        value ? tr("Volume %1%").arg(value) : tr("Muted"), value / 100.);
    if (level == value) return;
    level = value;
    if (level) unmuted = level;
    command({"set", "volume", QString::number(level)});
    QSettings settings;
    settings.setValue("volume", level);
    settings.setValue("unmuted", unmuted);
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
    command({"set", audio ? "audio-delay" : "sub-delay", value});
    const QString signedValue = value.startsWith('-') ? value : "+" + value;
    emit indicatorRequested(audio ? "audio" : "cc",
        (audio ? tr("Audio %1 s") : tr("Subtitles %1 s")).arg(signedValue), -1);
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
    command({"set", audio ? "aid" : "sid", id ? QString::number(id) : "no"});
    if (!audio && id) command({"set", "sub-visibility", "yes"});
    const QString label = !id ? tr("Subtitles off") :
        (audio ? tr("Audio %1/%2 · %3") : tr("Subtitles %1/%2 · %3"))
            .arg(index + 1).arg(tracks.size()).arg(tracks[index].toMap()["label"].toString());
    emit indicatorRequested(audio ? "audio" : "cc", label, -1);
}
void Playback::readTracks(const mpv_node &tracks) {
    audioTracks.clear();
    subtitleTracks.clear();
    if (tracks.format == MPV_FORMAT_NODE_ARRAY) {
        for (int i = 0; i < tracks.u.list->num; ++i) {
            const auto &track = tracks.u.list->values[i];
            if (track.format != MPV_FORMAT_NODE_MAP) continue;
            QString type, name, language;
            int id = 0;
            bool selected = false;
            const auto &fields = *track.u.list;
            for (int j = 0; j < fields.num; ++j) {
                const QByteArray key(fields.keys[j]);
                const auto &v = fields.values[j];
                if (key == "id" && v.format == MPV_FORMAT_INT64) id = int(v.u.int64);
                if (key == "selected" && v.format == MPV_FORMAT_FLAG) selected = v.u.flag;
                if (v.format != MPV_FORMAT_STRING) continue;
                if (key == "type") type = QString::fromUtf8(v.u.string);
                if (key == "title") name = QString::fromUtf8(v.u.string);
                if (key == "lang") language = QString::fromUtf8(v.u.string);
            }
            if (type != "audio" && type != "sub") continue;
            if (name.isEmpty()) name = tr("Track %1").arg(id);
            if (!language.isEmpty()) name += " · " + language;
            auto &list = type == "audio" ? audioTracks : subtitleTracks;
            list.append(QVariantMap{{"trackId", id}, {"label", name}, {"selected", selected}});
        }
    }
    emit tracksChanged();
}
void Playback::scanFolder() {
    // Match FolderQueue's single-directory scope without blocking the UI on network mounts.
    const QFileInfo current(file);
    episodes = {current.fileName()};
    episode = 0;
    emit folderChanged();
    auto *scan = new QFutureWatcher<QStringList>(this);
    connect(scan, &QFutureWatcherBase::finished, this, [this, current, scan] {
        scan->deleteLater();
        if (file != current.filePath()) return;
        episodes = scan->result();
        episode = episodes.indexOf(current.fileName());
        emit folderChanged();
    });
    scan->setFuture(QtConcurrent::run([current] {
        const QStringList types = QStringLiteral("mkv mp4 m4v mov avi webm mpg mpeg ts m2ts wmv flv ogv mp3 m4a aac flac wav aiff ogg opus").split(' ');
        QStringList files{current.fileName()};
        for (const auto &entry : current.dir().entryInfoList(QDir::Files | QDir::Readable, QDir::Unsorted)) {
            if (entry.fileName() != current.fileName() && types.contains(entry.suffix().toLower()))
                files.append(entry.fileName());
        }
        QCollator order(QLocale().language() == QLocale::C ? QLocale(QLocale::English) : QLocale());
        order.setNumericMode(true);
        order.setCaseSensitivity(Qt::CaseInsensitive);
        std::sort(files.begin(), files.end(), [&](const QString &a, const QString &b) {
            const int cmp = order.compare(a, b);
            return cmp ? cmp < 0 : a < b;
        });
        return files;
    }));
}
void Playback::openEpisode(int index) {
    if (index >= 0 && index < episodes.size() && index != episode)
        open(QFileInfo(file).dir().filePath(episodes.at(index)));
}
void Playback::stepEpisode(int direction) {
    if (!loaded || (direction != -1 && direction != 1)) return;
    const int index = episode + direction;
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
void Playback::togglePause() {
    if (!loaded) return;
    // Read the engine directly so two presses before the next property notification
    // still toggle twice. Automatic pauses (including EOF) never enter this path.
    int current = 0, eof = 0;
    if (mpv_get_property(handle(), "pause", MPV_FORMAT_FLAG, &current) < 0) return;
    if (mpv_get_property(handle(), "eof-reached", MPV_FORMAT_FLAG, &eof) >= 0 && eof) {
        const char *restart[] = {"seek", "0", "absolute+exact", nullptr};
        if (mpv_command(handle(), restart) < 0) return;
    }
    int next = !current;
    const int result = mpv_set_property(handle(), "pause", MPV_FORMAT_FLAG, &next);
    if (result < 0) { fail(mpv_error_string(result)); return; }
    paused = next;
    if (paused) {
        double time = 0;
        if (mpv_get_property(handle(), "time-pos", MPV_FORMAT_DOUBLE, &time) >= 0) position = time;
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
void Playback::seekTo(double seconds, bool forward) {
    if (!loaded || !std::isfinite(seconds) || duration <= 0) return;
    const double target = qBound(0., seconds, duration);
    command({"seek", QString::number(target), "absolute+exact"});
    emit seekRequested(target, forward);
}
void Playback::open(const QString &path) {
    QFileInfo info(path);
    if (!info.isFile()) { fail(tr("Cannot open %1").arg(path)); return; }
    save();
    emit mediaChanging();
    clearPreview();
    thumbnails.clear();
    file = info.canonicalFilePath();
    title = info.fileName();
    scanFolder();
    resumeKey = "resume/" + QCryptographicHash::hash(file.toUtf8(), QCryptographicHash::Sha256).toHex();
    loaded = false;
    position = duration = 0;
    error.clear();
    if (ready) {
        command({"set", "audio-delay", "0"});
        command({"set", "sub-delay", "0"});
    }
    emit changed();
    if (ready) load();
}
void Playback::load() {
    const double start = QSettings().value(resumeKey, 0.).toDouble();
    // The start position belongs to this playlist entry, including rapid replacements.
    command({"loadfile", file, "replace", "-1", "start=" + QString::number(start)});
}
void Playback::save() {
    if (loaded && duration > 0 && !resumeKey.isEmpty())
        QSettings().setValue(resumeKey, position < duration - 1 ? position : 0.);
}
void Playback::drain() {
    bool dirty = false;
    for (;;) {
        mpv_event *event = mpv_wait_event(handle(), 0);
        if (event->event_id == MPV_EVENT_NONE) break;
        if (event->event_id == MPV_EVENT_FILE_LOADED) {
            char *path = mpv_get_property_string(handle(), "path");
            loaded = path && QFileInfo(QString::fromUtf8(path)).canonicalFilePath() == file;
            mpv_free(path);
        } else if (event->event_id == MPV_EVENT_END_FILE) {
            auto *end = static_cast<mpv_event_end_file *>(event->data);
            if (end->reason == MPV_END_FILE_REASON_ERROR) fail(mpv_error_string(end->error));
        } else if (event->event_id == MPV_EVENT_COMMAND_REPLY && event->error < 0) {
            fail(mpv_error_string(event->error));
        } else if (event->event_id == MPV_EVENT_PROPERTY_CHANGE) {
            auto *p = static_cast<mpv_event_property *>(event->data);
            if (!p->data) continue;
            const QByteArray name(p->name);
            if (name == "track-list") {
                readTracks(*static_cast<mpv_node *>(p->data));
                continue;
            }
            if (name == "audio-delay") audioDelay = *static_cast<double *>(p->data);
            if (name == "sub-delay") subtitleDelay = *static_cast<double *>(p->data);
            if (name == "time-pos") position = *static_cast<double *>(p->data);
            if (name == "duration") duration = *static_cast<double *>(p->data);
            if (name == "pause") paused = *static_cast<int *>(p->data);
            if (name == "sub-visibility") subtitles = *static_cast<int *>(p->data);
            dirty = true;
        }
    }
    if (dirty) emit changed();
}
void Playback::requestPreview(double seconds) {
    if (!loaded || duration <= 0 || !std::isfinite(seconds)) return;
    const qint64 next = qMax<qint64>(0, std::floor(qMin(seconds, duration - .1)));
    if (next == desiredSecond && (next == previewSecond || decoder.state() != QProcess::NotRunning)) return;
    desiredSecond = next;
    if (const auto *hit = thumbnails.object(next)) showPreview(next, *hit);
    else startPreview();
}
void Playback::showPreview(qint64 second, const QImage &image) {
    if (second == previewSecond) return;
    images->set(image);
    previewSecond = second;
    preview = QString("image://frames/%1").arg(++revision);
    emit previewChanged();
}
void Playback::clearPreview() {
    desiredSecond = -1;
    decodingFile.clear();
    if (decoder.state() != QProcess::NotRunning) decoder.kill();
    previewSecond = -1;
    preview.clear();
    emit previewChanged();
}
void Playback::startPreview() {
    if (desiredSecond < 0 || decoder.state() != QProcess::NotRunning) return;
    decodingSecond = desiredSecond;
    decodingFile = file;
    decoder.start("ffmpeg", {"-nostdin", "-loglevel", "error", "-threads", "1", "-filter_threads", "1",
        "-ss", QString::number(desiredSecond), "-i", file, "-frames:v", "1", "-an", "-sn",
        "-vf", "scale=192:108:force_original_aspect_ratio=decrease", "-f", "image2pipe",
        "-c:v", "mjpeg", "-threads", "1", "pipe:1"});
}
