#include "Playback.h"
#include <QCryptographicHash>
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

Playback::Playback(PreviewImages *provider) : images(provider) {
    client.reset(mpv_create());
    if (!client) qFatal("Cannot create libmpv");
    for (const auto &[name, value] : {std::pair{"vo", "libmpv"}, {"hwdec", "auto-safe"},
            {"keep-open", "yes"}, {"load-scripts", "no"}, {"ytdl", "no"},
            {"config", "no"}, {"sub-auto", "fuzzy"}, {"video-timing-offset", "0"}})
        mpv_set_option_string(handle(), name, value);
    if (mpv_initialize(handle()) < 0) qFatal("Cannot initialize libmpv");
    mpv_observe_property(handle(), 0, "time-pos", MPV_FORMAT_DOUBLE);
    mpv_observe_property(handle(), 0, "duration", MPV_FORMAT_DOUBLE);
    mpv_observe_property(handle(), 0, "pause", MPV_FORMAT_FLAG);
    mpv_observe_property(handle(), 0, "sub-visibility", MPV_FORMAT_FLAG);
    mpv_set_wakeup_callback(handle(), [](void *ctx) {
        auto *self = static_cast<Playback *>(ctx);
        QMetaObject::invokeMethod(self, &Playback::drain, Qt::QueuedConnection);
    }, this);
    debounce.setInterval(85);
    debounce.setSingleShot(true);
    connect(&debounce, &QTimer::timeout, this, &Playback::startPreview);
    connect(&decoder, &QProcess::finished, this, [this](int code) {
        const auto data = decoder.readAllStandardOutput();
        if (decodingFile == file && decodingSecond == desiredSecond && desiredSecond >= 0 && code == 0) {
            const QImage image = QImage::fromData(data);
            if (!image.isNull()) {
                images->set(image);
                preview = QString("image://frames/%1").arg(++revision);
                emit previewChanged();
            }
        } else if (desiredSecond >= 0 && (decodingFile != file || decodingSecond != desiredSecond)) {
            debounce.start();
        }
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
void Playback::addSubtitles(const QString &path) { command({"sub-add", path, "select"}); }
void Playback::toggleSubtitles() { command({"cycle", "sub-visibility"}); }
void Playback::togglePause() { command({"cycle", "pause"}); }
void Playback::seek(double seconds) {
    if (loaded) command({"seek", QString::number(qBound(0., seconds, duration)), "absolute+exact"});
}
void Playback::open(const QString &path) {
    QFileInfo info(path);
    if (!info.isFile()) { fail(tr("Cannot open %1").arg(path)); return; }
    save();
    clearPreview();
    file = info.canonicalFilePath();
    title = info.fileName();
    resumeKey = "resume/" + QCryptographicHash::hash(file.toUtf8(), QCryptographicHash::Sha256).toHex();
    loaded = false;
    position = duration = 0;
    error.clear();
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
    if (!loaded || duration <= 0) return;
    const qint64 next = qMax<qint64>(0, std::floor(qMin(seconds, duration - .1)));
    if (next == desiredSecond) return;
    desiredSecond = next;
    if (!preview.isEmpty()) { preview.clear(); emit previewChanged(); }
    debounce.start();
}
void Playback::clearPreview() {
    desiredSecond = -1;
    debounce.stop();
    if (decoder.state() != QProcess::NotRunning) decoder.kill();
    preview.clear();
    emit previewChanged();
}
void Playback::startPreview() {
    if (desiredSecond < 0 || decoder.state() != QProcess::NotRunning) return;
    decodingSecond = desiredSecond;
    decodingFile = file;
    decoder.start("ffmpeg", {"-nostdin", "-loglevel", "error", "-ss", QString::number(desiredSecond),
        "-i", file, "-frames:v", "1", "-vf", "scale=192:-2", "-an", "-f", "image2pipe", "-c:v", "mjpeg", "pipe:1"});
}
