#include "History.h"
#include "MediaExtraction.h"
#include "AudioThumbnail.h"
#include "MediaTypes.h"
#include "SwiftHistory.h"
#include "PlaybackStore.h"
#include "TVmaze.h"
#include <QDateTime>
#include <QDesktopServices>
#include <QFileDialog>
#include <QSaveFile>
#include <QStandardPaths>
#include <QCryptographicHash>
#include <QFile>
#include <QDeadlineTimer>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSettings>
#include <QSet>
#include <QCoreApplication>
#include <QUrl>
#include <QScopeGuard>
#include <QtConcurrentRun>
#include <algorithm>
#include <optional>
#ifdef Q_OS_LINUX
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#endif
#include <atomic>

namespace {
constexpr int limit = 50;
constexpr auto key = "history/recent";

QString imageUrl(const QString &path, const QString &kind) {
    const auto encoded = path.toUtf8().toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
    return QStringLiteral("image://history/%1/%2").arg(kind, QString::fromLatin1(encoded));
}

// Clearing History invalidates stills that are still being decoded.
std::atomic_uint stillGeneration{0};

class StillResponse final : public QQuickImageResponse {
public:
    explicit StillResponse(const std::atomic_bool &closing) : closing(closing) {}
    QQuickTextureFactory *textureFactory() const override {
        return QQuickTextureFactory::textureFactoryForImage(frame);
    }
    void cancel() override { left = true; }
    void extract(QString id, QCache<QString, QImage> &frames, QCache<QString, bool> &failures) {
        // Transparent placeholder for missing or undecodable media.
        frame = QImage(1, 1, QImage::Format_RGBA8888);
        frame.fill(Qt::transparent);
        if (cancelled()) return;
        const auto generation = stillGeneration.load();
        // Card stills outlast their files, so cards for unplugged drives keep their pictures.
        const bool keep = id.startsWith("keep/");
        if (keep) id = id.mid(5);
        const auto path = QString::fromUtf8(QByteArray::fromBase64(id.section('/', 1).toLatin1(), QByteArray::Base64UrlEncoding));
        const QFileInfo info(path);
        if (!info.isAbsolute()) return;
        const bool audio = id.startsWith("audio/");
        const auto kept = keep ? keptStill(path, audio) : QString();
        if (!info.isFile() || !info.isReadable()) {
            if (!kept.isEmpty() && !cancelled()) {
                const QImage image(kept);
                if (!image.isNull()) frame = image;
            }
            return;
        }
        const auto cacheKey = id + ":" + QString::number(info.size()) + ":" + QString::number(info.lastModified().toMSecsSinceEpoch());
        if (auto *hit = frames.object(cacheKey)) {
            frame = *hit;
            return;
        }
        if (cancelled() || failures.contains(cacheKey)) return;
        QImage image;
        if (id.startsWith("audio/")) {
            QFile source(path);
            if (source.open(QIODevice::ReadOnly)) image = audioThumbnail(source, 360);
        } else {
            const auto made = videoFrame(path, id.section('/', 0, 0).toDouble());
            if (!made) return;
            image = *made;
        }
        if (cancelled()) return;
        if (image.isNull()) {
            failures.insert(cacheKey, new bool(true));
            return;
        }
        frame = image;
        frames.insert(cacheKey, new QImage(image), int(image.sizeInBytes()));
        if (!kept.isEmpty() && generation == stillGeneration.load()) keepStill(kept, image, audio);
    }
private:
    bool cancelled() const { return left || closing; }
    // Nothing when FFmpeg never got to look at the file, so that it can be tried again.
    std::optional<QImage> videoFrame(const QString &path, double seconds) {
        auto *decoder = new MediaProcess;
        // An FFmpeg that takes its time to end holds up neither the next picture nor quitting.
        const auto leave = qScopeGuard([&decoder] { MediaExtraction::stop(decoder); });
        decoder->setStandardErrorFile(MediaProcess::nullDevice());
        const QDeadlineTimer limit(4000);
        const auto stopped = [&] { return cancelled() || limit.hasExpired(); };
        if (!MediaExtraction::startAndBlock(decoder, "ffmpeg", HistoryStills::arguments(path, seconds), stopped)) return {};
        while (decoder->state() != QProcess::NotRunning && !decoder->waitForFinished(60))
            if (stopped()) return QImage();
        if (decoder->exitStatus() != QProcess::NormalExit || decoder->exitCode()) return QImage();
        return QImage::fromData(decoder->readAllStandardOutput(), "JPEG");
    }
    static QString keptStill(const QString &path, bool audio) {
        const auto folder = HistoryStills::folder();
        if (folder.isEmpty()) return {};
        const auto name = QCryptographicHash::hash((audio ? "audio:" : "video:") + path.toUtf8(), QCryptographicHash::Sha256).toHex();
        return folder + "/" + QString::fromLatin1(name) + (audio ? ".png" : ".jpg");
    }
    static void keepStill(const QString &file, const QImage &image, bool audio) {
        if (!QDir().mkpath(QFileInfo(file).path())) return;
        QSaveFile out(file);
        if (!out.open(QIODevice::WriteOnly) || !image.save(&out, audio ? "PNG" : "JPG", audio ? -1 : 85) || !out.commit()) return;
        // History holds 50 files. Drop the stills that have gone longest without an update.
        auto kept = QDir(QFileInfo(file).path()).entryInfoList(QDir::Files, QDir::Time);
        while (kept.size() > 64) QFile::remove(kept.takeLast().filePath());
    }
    const std::atomic_bool &closing;
    std::atomic_bool left{false};
    QImage frame;
};

QString clockText(double seconds) {
    const auto time = qint64(seconds);
    const auto two = [](qint64 n) { return QString::number(n).rightJustified(2, '0'); };
    return (time >= 3600 ? QString::number(time / 3600) + ":" + two(time / 60 % 60)
                         : QString::number(time / 60)) + ":" + two(time % 60);
}

QVariantMap summary(double position, double duration) {
    PlaybackRecord record;
    record.position = position;
    record.duration = duration;
    const int percent = record.percent();
    const auto status = record.watched() ? History::tr("Watched") : percent > 0 ?
        clockText(position) + " / " + clockText(duration) : History::tr("Not started");
    return {{"percent", percent}, {"status", status}, {"watched", record.watched()},
            {"clock", duration > 0 ? clockText(position) + " / " + clockText(duration) : clockText(position)}};
}

QVariantMap readRecords(const QDir &dir, const QStringList &files, bool includeBookmarks = false) {
    QVariantMap result;
    PlaybackStore store;
    for (const auto &name : files) {
        const auto record = store.load(dir.filePath(name));
        auto row = summary(record.position, record.duration);
        if (includeBookmarks && !record.bookmarks.isEmpty()) {
            row["marks"] = record.bookmarks;
            row["bookmarks"] = record.bookmarks.size();
        }
        if (record.duration > 0 || row.contains("marks")) result.insert(name, row);
    }
    return result;
}

// Older history and imported rows predate playback's track detection.
bool isAudio(const QVariantMap &row) {
    if (row.contains("audio")) return row["audio"].toBool();
    return audioSuffixes().contains(QFileInfo(row["path"].toString()).suffix().toLower());
}

void nameRow(QVariantMap &row, const QFileInfo &file) {
    row["name"] = file.fileName();
    if (row.value("audio").toBool()) {
        const auto title = row.value("trackTitle").toString();
        row["show"] = file.dir().dirName();
        row["title"] = title.isEmpty() ? file.completeBaseName() : title;
        row["format"] = file.suffix().toUpper();
        row["still"] = imageUrl(file.filePath(), "audio");
        return;
    }
    // Use the same release-name parser for local titles and opt-in online matching.
    const auto parsed = TVmaze::parse(file.filePath());
    const auto folder = file.dir();
    const auto title = file.completeBaseName();
    static const QRegularExpression season(R"(^(season|temporada|s)[ ._-]*\d+$)", QRegularExpression::CaseInsensitiveOption);
    const auto show = season.match(folder.dirName()).hasMatch()
        ? QFileInfo(folder.absolutePath()).dir().dirName() : folder.dirName();
    row["show"] = parsed.value("name", show.isEmpty() ? title : show);
    const bool episode = parsed.contains("episode") && parsed["episode"].toInt() > 0;
    row["episodeLabel"] = episode
        ? History::tr("Season %1 · Episode %2").arg(parsed["season"].toInt()).arg(parsed["episode"].toInt())
        : title;
    row["episodeCode"] = episode ? QString("S%1E%2").arg(parsed["season"].toInt()).arg(parsed["episode"].toInt(), 2, 10, QChar('0'))
        : title;
    auto suffix = parsed["suffix"].toString().replace('.', ' ').replace('_', ' ').simplified();
    row["title"] = row["episodeLabel"].toString() + (suffix.isEmpty() ? QString() : "  ·  " + suffix);
}

QString normalize(const QString &text) {
    static const QRegularExpression punctuation(R"([^\p{L}\p{N}\s])");
    return text.normalized(QString::NormalizationForm_D).toCaseFolded().remove(punctuation).simplified();
}
}

QString HistoryStills::url(const QString &path, double seconds) {
    return imageUrl(path, QString::number(qint64(seconds)));
}

QString HistoryStills::folder() {
    const auto base = QCoreApplication::arguments().contains("--headless")
        ? QFileInfo(QSettings().fileName()).absolutePath() : QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    return base.isEmpty() ? QString() : base + "/history-stills";
}

QStringList HistoryStills::arguments(const QString &path, double seconds) {
    QStringList args{"-nostdin", "-v", "error", "-threads", "1", "-filter_threads", "1"};
    // Seeking, even to zero, can skip the sole attached picture in an MP3.
    if (seconds >= 1) args << "-ss" << QString::number(qint64(seconds));
    return args << "-i" << path << "-map" << "0:v:0" << "-frames:v" << "1"
                << "-vf" << "scale=448:300:force_original_aspect_ratio=decrease" << "-f" << "image2pipe"
                << "-c:v" << "mjpeg" << "-threads" << "1" << "pipe:1";
}

QQuickImageResponse *HistoryStills::requestImageResponse(const QString &id, const QSize &) {
    auto *response = new StillResponse(closing);
    pool.start([this, id, response] {
        if (!closing) response->extract(id, frames, failures);
        // Qt deletes the response as soon as it handles this signal. Emitting it here would leave this
        // thread inside the signal of a deleted object, so let the response's own thread emit it.
        QMetaObject::invokeMethod(response, &QQuickImageResponse::finished, Qt::QueuedConnection);
    });
    return response;
}

History::History() {
    removalTimer.setSingleShot(true);
    removalTimer.setTimerType(Qt::PreciseTimer);
    connect(&removalTimer, &QTimer::timeout, this, &History::forgetRemoval);
    // Look for drives coming and going while History is on screen or a card waits
    // for one. Listing volumes can stall on an offline network drive, so it runs
    // off the interface thread.
    mountTimer.setInterval(3000);
    connect(&mountTimer, &QTimer::timeout, this, &History::pollMounts);
    QSettings settings;
    if (settings.contains(key)) {
        entries = QJsonDocument::fromJson(settings.value(key).toByteArray()).array().toVariantList();
        return;
    }
    // Import only on first use and only from an explicitly supplied copy. Swift dates
    // count seconds from 2001. Never follow bookmarks or write back to this file.
    QFile copy(qEnvironmentVariable("PLAYER_QT_IMPORT_HISTORY"));
    if (copy.fileName().isEmpty() || !copy.open(QIODevice::ReadOnly)) return;
    const auto document = QJsonDocument::fromJson(copy.readAll());
    if (!document.isArray()) return;
    entries = swiftHistory(document.array(), limit);
    persist();
}

bool History::supportsMedia(const QFileInfo &info) {
    return mediaSuffixes().contains(info.suffix().toLower());
}

QStringList History::folderFiles(const QDir &directory, QHash<QString, QString> *links) {
    QStringList files;
    // macOS leaves a "._" file beside each file on a drive that can't hold its extra data. Only Windows lists them.
    for (const auto &entry : directory.entryInfoList(QDir::Files | QDir::Readable, QDir::Unsorted))
        if (supportsMedia(entry) && !entry.fileName().startsWith("._")) {
            files.append(entry.fileName());
            if (links && entry.isSymbolicLink()) links->insert(entry.fileName(), entry.canonicalFilePath());
        }
    sortNaturally(files);
    return files;
}

QStringList History::once(const QDir &directory, const QStringList &files, const QHash<QString, QString> &links, const QString &current) {
    if (links.isEmpty()) return files;
    const auto real = [&](const QString &name) { return links.value(name, directory.filePath(name)); };
    QSet<QString> seen{real(current)};
    QStringList found;
    for (const auto &name : files) {
        const auto file = real(name);
        if (name != current && seen.contains(file)) continue;
        seen.insert(file);
        found.append(name);
    }
    return found;
}

void History::persist() {
    QSettings().setValue(key, QJsonDocument(QJsonArray::fromVariantList(entries)).toJson(QJsonDocument::Compact));
    emit changed();
}

void History::opened(const QString &path, double duration, int bookmarkCount, const QString &chapter,
                     bool audio, const QString &trackTitle, const QString &artist, const Volume &volume) {
    forgetRemoval();
    double position = 0;
    for (int i = 0; i < entries.size(); ++i)
        if (entries[i].toMap()["path"] == path) {
            position = entries.takeAt(i).toMap()["position"].toDouble();
            break;
        }
    QVariantMap row{{"path", path}, {"duration", duration}, {"position", position}, {"audio", audio},
        {"bookmarks", bookmarkCount}, {"chapter", chapter}, {"date", QDateTime::currentSecsSinceEpoch()}};
    if (audio) {
        row["trackTitle"] = trackTitle;
        row["artist"] = artist;
    }
    // Remember the drive, so History can ask for it by name once it's unplugged.
    if (!volume.isEmpty()) row["volume"] = volume.toMap();
    entries.prepend(row);
    if (entries.size() > limit) entries.removeLast();
    folders.clear();
    persist();
}

void History::enter(const QString &path) {
    activeFolder = QFileInfo(path).absolutePath();
    ++episodeRevision;
    episodeRecords.clear();
    status.clear();
    emit folderChanged();
}

void History::updateProgress(const QString &path, double position, double duration, int bookmarkCount, const QString &chapter) {
    for (auto &entry : entries) {
        auto row = entry.toMap();
        if (row["path"] != path) continue;
        row["position"] = position;
        row["duration"] = duration;
        row["bookmarks"] = bookmarkCount;
        row["chapter"] = chapter;
        if (entry != row) {
            entry = row;
            persist();
        }
        break;
    }
}

void History::removeFile(const QString &path) {
    removeMatching(QFileInfo(path).fileName(), [&](const QVariantMap &row) { return row["path"] == path; });
}

void History::removeFolder(const QString &folder, bool audio) {
    const auto name = QDir(folder).dirName();
    removeMatching(name.isEmpty() ? folder : name, [&](const QVariantMap &row) {
        return isAudio(row) == audio && QFileInfo(row["path"].toString()).absolutePath() == folder;
    });
}

void History::removeMatching(const QString &name, const std::function<bool(const QVariantMap &)> &matches) {
    // Keep only removed rows so progress updates to other files survive Undo.
    QList<QPair<int, QVariant>> rows;
    for (int i = 0; i < entries.size(); ++i)
        if (matches(entries.at(i).toMap())) rows.append({i, entries.at(i)});
    if (rows.isEmpty()) return;
    for (auto it = rows.crbegin(); it != rows.crend(); ++it) entries.removeAt(it->first);
    removed = std::move(rows);
    removalName = name;
    removalTimer.start(5000);
    emit removalChanged();
    persist();
}

void History::forgetRemoval() {
    if (removed.isEmpty()) return;
    removalTimer.stop();
    removed.clear();
    removalName.clear();
    emit removalChanged();
}

void History::undoRemoval() {
    if (removed.isEmpty()) return;
    for (const auto &[index, entry] : std::as_const(removed)) entries.insert(index, entry);
    forgetRemoval();
    persist();
}

void History::clearType(bool audio) {
    forgetRemoval();
    entries.removeIf([audio](const QVariant &entry) { return isAudio(entry.toMap()) == audio; });
    // Audio stills are PNG covers and waveforms, video stills JPEG frames.
    ++stillGeneration;
    const auto folder = HistoryStills::folder();
    if (!folder.isEmpty()) {
        const QDir stills(folder);
        for (const auto &still : stills.entryList({audio ? "*.png" : "*.jpg"}, QDir::Files)) QFile::remove(stills.filePath(still));
    }
    persist();
}

void History::clear() {
    forgetRemoval();
    entries.clear();
    folders.clear();
    watchMounts();
    ++stillGeneration;
    const auto stills = HistoryStills::folder();
    if (!stills.isEmpty()) QDir(stills).removeRecursively();
    persist();
}

void History::reveal(const QString &folder, const std::function<void()> &failed) {
    // The file manager would keep Player waiting for a drive that doesn't answer.
    revealing.ask([folder] { return QFileInfo::exists(folder); }, [folder, failed](bool there) {
        if (!there || !QDesktopServices::openUrl(QUrl::fromLocalFile(folder))) failed();
    });
}

void History::revealFile(const QString &path) {
    revealing.ask([path] { return QFileInfo(path).isAbsolute() && QFileInfo(path).isFile(); }, [this, path](bool there) {
        if (!there) {
            emit revealFailed();
            return;
        }
#ifdef Q_OS_MACOS
        if (!QProcess::startDetached("/usr/bin/open", {"-R", path})) emit revealFailed();
#elif defined(Q_OS_WIN)
        if (!QProcess::startDetached("explorer.exe", {"/select,", QDir::toNativeSeparators(path)})) emit revealFailed();
#else
        const auto folder = QFileInfo(path).absolutePath();
#ifdef Q_OS_LINUX
        // Ask the file manager to select the file. Without a FileManager1 service,
        // open its folder as before.
        if (auto bus = QDBusConnection::sessionBus(); bus.isConnected()) {
            auto call = QDBusMessage::createMethodCall("org.freedesktop.FileManager1", "/org/freedesktop/FileManager1",
                                                       "org.freedesktop.FileManager1", "ShowItems");
            call << QStringList{QUrl::fromLocalFile(path).toString(QUrl::FullyEncoded)} << QString();
            auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(call, 3000), this);
            connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, folder](QDBusPendingCallWatcher *done) {
                if (done->isError()) reveal(folder);
                done->deleteLater();
            });
            return;
        }
#endif
        reveal(folder);
#endif
    });
}

QVariantMap History::lastVideo() const {
    for (const auto &entry : entries)
        if (const auto row = entry.toMap(); !isAudio(row)) return row;
    return {};
}

QStringList History::videos() const {
    QStringList files;
    for (const auto &entry : entries)
        if (const auto row = entry.toMap(); !isAudio(row)) files << row["path"].toString();
    return files;
}

QVariantMap History::entry(const QString &path) const {
    for (const auto &entry : entries)
        if (const auto row = entry.toMap(); row["path"] == path) return row;
    return {};
}

bool History::matches(const QString &text, const QString &query) const {
    const auto words = normalize(query).split(' ', Qt::SkipEmptyParts);
    if (words.isEmpty()) return true;
    const auto value = normalize(text);
    return std::all_of(words.cbegin(), words.cend(), [&](const QString &word) { return value.contains(word); });
}

QVariantMap History::progress(double position, double duration) const {
    return summary(position, duration);
}

void History::refreshEpisodes(const QStringList &files) {
    if (activeFolder.isEmpty()) return;
    const auto token = ++episodeRevision;
    status = tr("Loading…");
    emit folderChanged();
    auto *job = new QFutureWatcher<QVariantMap>(this);
    connect(job, &QFutureWatcherBase::finished, this, [this, token, job] {
        job->deleteLater();
        if (token != episodeRevision) return;
        episodeRecords = job->result();
        status = episodeRecords.take("").toString();
        emit folderChanged();
    });
    job->setFuture(QtConcurrent::run([dir = QDir(activeFolder), files]() -> QVariantMap {
        if (!dir.isReadable()) return {{"", History::tr("Folder unavailable")}};
        return readRecords(dir, files);
    }));
}

void History::refresh() {
    folders.clear();
    for (const auto &entry : entries) {
        const auto folder = QFileInfo(entry.toMap()["path"].toString()).absolutePath();
        if (!folders.contains(folder)) scan(folder);
    }
    emit changed();
}

void History::expand(const QString &folder, bool audio, bool expanded) {
    auto &state = folders[folder];
    (audio ? state.audio : state.video).expanded = expanded;
    if (expanded) scan(folder);
    emit changed();
}

void History::collapseAll() {
    bool any = false;
    for (auto &folder : folders) {
        any |= folder.video.expanded || folder.audio.expanded;
        folder.video.expanded = folder.audio.expanded = false;
    }
    if (any) emit changed();
}

void History::setNeedsProgress(bool enabled) {
    if (needsProgress == enabled) return;
    needsProgress = enabled;
    if (enabled) for (const auto &folder : folders.keys()) scan(folder);
}

QHash<QString, bool> History::folderTypes(const QString &folder, QStringList *bookmarked) const {
    QHash<QString, bool> types;
    for (const auto &entry : entries) {
        const auto row = entry.toMap();
        const QFileInfo file(row["path"].toString());
        if (file.absolutePath() != folder) continue;
        types.insert(file.fileName(), isAudio(row));
        if (bookmarked && row["bookmarks"].toInt() > 0) bookmarked->append(file.fileName());
    }
    return types;
}

static bool audioFile(const QHash<QString, bool> &types, const QString &name) {
    const auto known = types.constFind(name);
    return known != types.cend() ? known.value() : audioSuffixes().contains(QFileInfo(name).suffix().toLower());
}

QStringList History::playbackFiles(const QFileInfo &current, QStringList files, bool audio) const {
    auto types = folderTypes(current.absolutePath());
    types.insert(current.fileName(), audio);
    files.removeIf([&](const QString &name) { return audioFile(types, name) != audio; });
    return files;
}

void History::scan(const QString &folder) {
    auto &state = folders[folder];
    state.loading = true;
    state.revision = ++revision;
    auto *job = new QFutureWatcher<Folder>(this);
    connect(job, &QFutureWatcherBase::finished, this, [this, folder, job] {
        job->deleteLater();
        auto it = folders.find(folder);
        if (it == folders.end() || it->revision != job->result().revision) return;
        auto result = job->result();
        result.video.expanded = it->video.expanded;
        result.audio.expanded = it->audio.expanded;
        const auto moved = result.movedTo;
        // Its drive came back at another mount point or drive letter, so its files are about to follow.
        if (!moved.isEmpty()) result.loading = true;
        it.value() = std::move(result);
        if (moved.isEmpty()) return announce(folder);
        relocate(folder, moved, [this, folder, revision = it->revision](bool found) {
            const auto it = folders.find(folder);
            if (found || it == folders.end() || it->revision != revision) return;
            it->loading = false;
            announce(folder);
        });
    });
    QStringList bookmarked;
    const auto knownAudio = folderTypes(folder, &bookmarked);
    Volume recorded;
    for (const auto &entry : std::as_const(entries)) {
        const auto row = entry.toMap();
        if (row.contains("volume") && QFileInfo(row["path"].toString()).absolutePath() == folder) {
            recorded = Volume::fromMap(row["volume"].toMap());
            break;
        }
    }
    job->setFuture(QtConcurrent::run([dir = QDir(folder), result = state, full = needsProgress, bookmarked, knownAudio,
                                      recorded, volumes = volumes, volumeAt = volumeAt]() mutable {
        result.readable = dir.isReadable();
        result.place = Whereabouts::Present;
        result.volumeName.clear();
        result.movedTo.clear();
        // An empty mount point left behind, such as /mnt/drive, reads as an empty folder.
        const bool stale = result.readable && !recorded.isEmpty() && !onVolume(dir.path(), recorded, volumeAt(dir.path()));
        if (stale) result.readable = false;
        if (!result.readable) {
            const auto place = whereabouts(dir.path(), recorded, volumes(), stale);
            result.place = place.state;
            result.volumeName = place.volumeName;
            if (place.state == Whereabouts::Present && place.folder != dir.path()) result.movedTo = place.folder;
        }
        result.video.files.clear();
        result.audio.files.clear();
        result.links.clear();
        for (const auto &name : folderFiles(dir, &result.links)) {
            const bool audio = audioFile(knownAudio, name);
            (audio ? result.audio : result.video).files.append(name);
        }
        auto files = bookmarked;
        if (result.video.expanded || full) files.append(result.video.files);
        if (result.audio.expanded) files.append(result.audio.files);
        files.removeDuplicates();
        result.records = readRecords(dir, files, true);
        result.finished.clear();
        if (full) for (const auto &file : std::as_const(result.video.files))
            if (result.records.value(file).toMap()["watched"].toBool()) result.finished.append(file);
        result.loading = false;
        return result;
    }));
}

void History::announce(const QString &folder) {
    watchMounts();
    // Each notification rebuilds every History card. Publish scans that
    // finish together in one update without waiting for slower folders.
    const bool pending = !unannounced.isEmpty();
    unannounced.insert(folder);
    if (pending) return;
    QMetaObject::invokeMethod(this, [this] {
        unannounced.clear();
        emit changed();
    }, Qt::QueuedConnection);
}

// The followed video, if its folder is connected but didn't hold it when it was last read.
QString History::missing() const {
    if (followed.isEmpty()) return {};
    const QFileInfo file(followed);
    const auto folder = folders.constFind(file.absolutePath());
    if (folder == folders.cend() || folder->loading || folder->place == Whereabouts::Disconnected) return {};
    return folder->video.files.contains(file.fileName()) ? QString() : followed;
}

void History::pollMounts() {
    if (mountPoll) return;
    mountPoll = new QFutureWatcher<Poll>(this);
    connect(mountPoll, &QFutureWatcherBase::finished, this, [this, poll = mountPoll] {
        poll->deleteLater();
        mountPoll = nullptr;
        const auto [now, back] = poll->result();
        if (!mountTimer.isActive()) return;
        // Read its folder once per return, even if History still can't use the file.
        if (!back.isEmpty() && back != returned && back == missing()) recheck(QFileInfo(back).absolutePath());
        returned = back;
        // A network path such as \\nas\share comes back without mounting anything,
        // so look at waiting cards again every 30 seconds as well.
        const bool changed = now != mounts;
        if (!changed && ++quietPolls < 10) return;
        quietPolls = 0;
        // The first look also catches a drive mounted while its folder was scanned.
        const bool first = mounts.isNull();
        mounts = now;
        // A drive came or went, which is rare: look at every card again.
        QStringList stale;
        for (auto it = folders.cbegin(); it != folders.cend(); ++it)
            if (it->place == Whereabouts::Disconnected || (changed && !first)) stale << it.key();
        for (const auto &folder : std::as_const(stale)) scan(folder);
    });
    mountPoll->setFuture(QtConcurrent::run([state = mountState, file = missing()] {
        return Poll{state(), !file.isEmpty() && QFileInfo(file).isFile() ? file : QString()};
    }));
}

void History::watchMounts() {
    const bool waiting = std::any_of(folders.cbegin(), folders.cend(),
                                     [](const Folder &folder) { return folder.place == Whereabouts::Disconnected; });
    if ((waiting || (watching && !folders.isEmpty())) && !mountTimer.isActive()) {
        mounts = QString();
        quietPolls = 0;
        mountTimer.start();
        pollMounts(); // Note the drives now, so one unplugged in the next seconds counts.
    } else if (!waiting && !(watching && !folders.isEmpty())) {
        mountTimer.stop();
    }
}

void History::setWatching(bool enabled) {
    if (watching == enabled) return;
    watching = enabled;
    watchMounts();
}

void History::recheck(const QString &folder) {
    if (folders.contains(folder)) scan(folder);
}

void History::setVolumes(std::function<QList<Volume>()> source) {
    if (!source) {
        volumes = mountedVolumes;
        mountState = mountSignature;
        volumeAt = volumeOf;
        return;
    }
    volumes = source;
    mountState = [source] {
        QStringList roots;
        for (const auto &volume : source()) roots << volume.root + '\n' + volume.id;
        return roots.join('\n');
    };
    volumeAt = [source](const QString &path) {
        Volume found;
        for (const auto &volume : source())
            if ((path == volume.root || path.startsWith(volume.root + '/')) && volume.root.size() > found.root.size())
                found = volume;
        return found;
    };
}

void History::locate(const QString &folder) {
    // The place of an unplugged drive tells nothing, so start at home.
    const auto start = folders.value(folder).place == Whereabouts::Disconnected ? QDir::homePath() : DriveQuestion::startFolder(folder);
    const auto name = QDir(folder).dirName();
    const auto chosen = QFileDialog::getExistingDirectory(nullptr, tr("Locate “%1”").arg(name.isEmpty() ? folder : name), start);
    if (chosen.isEmpty()) return;
    relocate(folder, chosen, [this, folder, chosen](bool found) {
        if (found) return;
        for (const auto &entry : std::as_const(entries)) {
            const QFileInfo file(entry.toMap()["path"].toString());
            if (file.absolutePath() == folder) {
                emit relocateFailed(QDir(chosen).dirName(), file.fileName());
                return;
            }
        }
    });
}

void History::relocate(const QString &from, const QString &to, const std::function<void(bool)> &done) {
    const auto destination = QDir(QFileInfo(to).absoluteFilePath()).absolutePath();
    QStringList names;
    for (const auto &entry : std::as_const(entries)) {
        const QFileInfo file(entry.toMap()["path"].toString());
        if (file.absolutePath() == from) names << file.fileName();
    }
    struct Place {
        bool found = false;
        QVariantMap volume;
        // Of the files that the folder holds.
        QHash<QString, PlaybackRecord> records;
    };
    relocating.ask([from, destination, names, volumeAt = volumeAt] {
        if (destination == from) return Place{QFileInfo(from).isDir(), {}, {}};
        Place place;
        for (const auto &name : names)
            if (const auto path = QDir(destination).filePath(name); QFileInfo(path).isFile()) place.records.insert(name, PlaybackStore().load(path));
        place.found = !place.records.isEmpty();
        if (place.found) place.volume = volumeAt(destination).toMap();
        return place;
    }, [this, from, destination, done](const Place &place) {
        if (place.found && destination != from) move(from, destination, place.volume, place.records);
        done(place.found);
    });
}

// Moves only the files the folder holds. Any others keep their place and their card.
void History::move(const QString &from, const QString &to, const QVariantMap &volume, const QHash<QString, PlaybackRecord> &records) {
    forgetRemoval();
    for (auto &entry : entries) {
        auto row = entry.toMap();
        const QFileInfo file(row["path"].toString());
        if (file.absolutePath() != from || !records.contains(file.fileName())) continue;
        const auto path = QDir(to).filePath(file.fileName());
        row["path"] = path;
        if (volume.isEmpty()) row.remove("volume");
        else row["volume"] = volume;
        entry = row;
        // A copy on another drive has no record of its own. Resume where History left off.
        const double position = row["position"].toDouble(), duration = row["duration"].toDouble();
        // It can have been played since the drive was asked.
        auto record = PlaybackStore().latest(records[file.fileName()]);
        if (duration <= 0 || record.hasSavedData()) continue;
        record.position = position;
        record.duration = duration;
        PlaybackStore().save(path, record);
    }
    // The copy may already have its own History. Keep the latest play of each file.
    QSet<QString> seen;
    for (qsizetype i = 0; i < entries.size();) {
        const auto path = entries.at(i).toMap()["path"].toString();
        if (seen.contains(path)) {
            entries.removeAt(i);
        } else {
            seen.insert(path);
            ++i;
        }
    }
    folders.remove(from);
    persist();
    scan(to);
    // Files the chosen folder didn't hold keep their card at the old place.
    if (std::any_of(entries.cbegin(), entries.cend(), [&](const QVariant &entry) {
            return QFileInfo(entry.toMap()["path"].toString()).absolutePath() == from;
        })) scan(from);
    watchMounts();
}

QVariantList History::groups() const {
    QList<QVariantList> grouped;
    QHash<QPair<QString, bool>, qsizetype> groupIndex;
    for (const auto &entry : entries) {
        auto row = entry.toMap();
        const QFileInfo file(row["path"].toString());
        const bool audio = isAudio(row);
        row["audio"] = audio;
        const auto key = qMakePair(file.absolutePath(), audio);
        nameRow(row, file);
        row.insert(summary(row["position"].toDouble(), row["duration"].toDouble()));
        row["recent"] = true;
        const auto date = QDateTime::fromSecsSinceEpoch(row["date"].toLongLong()).date();
        const auto days = date.daysTo(QDate::currentDate());
        row["when"] = days == 0 ? tr("Today") : days == 1 ? tr("Yesterday") : QLocale().toString(date, "MMMM d, yyyy");
        // The first play for each folder and media type sets its place and resume target.
        if (!groupIndex.contains(key)) {
            groupIndex.insert(key, grouped.size());
            grouped.append(QVariantList{});
        }
        grouped[groupIndex.value(key)].append(row);
    }
    QVariantList result;
    for (auto &rows : grouped) {
        const auto folder = QFileInfo(rows.first().toMap()["path"].toString()).absolutePath();
        const auto state = folders.value(folder);
        const bool audio = rows.first().toMap()["audio"].toBool();
        const auto &section = audio ? state.audio : state.video;
        const QDir dir(folder);
        QHash<QString, QVariantMap> recent;
        for (auto &value : rows) {
            auto row = value.toMap();
            const auto name = row["name"].toString();
            row["available"] = section.files.contains(name);
            row["marks"] = state.records.value(name).toMap()["marks"].toList();
            recent.insert(name, row);
            value = row;
        }
        auto card = rows.first().toMap();
        const auto once = History::once(dir, section.files, state.links, card["name"].toString());
        const int index = once.indexOf(card["name"].toString());
        card["folder"] = folder;
        const auto home = QDir::homePath();
        card["displayFolder"] = QDir::toNativeSeparators(folder == home || folder.startsWith(home + "/")
                                                            ? "~" + folder.mid(home.size()) : folder);
        card["filenames"] = section.files;
        card["once"] = once;
        card["finished"] = audio ? QStringList{} : state.finished;
        card["expanded"] = section.expanded;
        card["loading"] = state.loading;
        card["readable"] = state.readable;
        card["place"] = state.loading ? QString() : state.place == Whereabouts::Disconnected ? QStringLiteral("disconnected")
            : state.place == Whereabouts::Missing ? QStringLiteral("missing") : QString();
        if (card["place"] == "disconnected") {
            card["drive"] = state.volumeName;
            const auto item = card.value("episodeCode", card["title"]).toString();
            const auto volume = state.volumeName;
            card["placeText"] = card["watched"].toBool()
                ? (volume.isEmpty() ? tr("Connect its drive to continue after %1").arg(item)
                                    : tr("Connect “%1” to continue after %2").arg(volume, item))
                : (volume.isEmpty() ? tr("Connect its drive to continue with %1").arg(item)
                                    : tr("Connect “%1” to continue with %2").arg(volume, item));
        } else if (card["place"] == "missing") {
            card["placeText"] = tr("This folder was moved, renamed or deleted.");
        }
        // Cards keep their last still while their files are away.
        const double position = card["position"].toDouble();
        const double sample = position > 1 && !card["watched"].toBool() ? position : card["duration"].toDouble() * .3;
        card["still"] = imageUrl(card["path"].toString(), audio ? QStringLiteral("keep/audio")
                                                                : "keep/" + QString::number(qint64(sample)));
        card["next"] = index >= 0 && index + 1 < once.size() ? dir.filePath(once.at(index + 1)) : QString();
        card["history"] = rows;
        if (section.expanded) {
            QVariantList files;
            for (const auto &name : section.files) {
                auto file = recent.value(name, {{"name", name}, {"path", dir.filePath(name)}, {"recent", false},
                    {"audio", audio}, {"available", true}, {"status", tr("Not started")}, {"percent", 0}});
                if (!file.contains("title")) nameRow(file, QFileInfo(dir.filePath(name)));
                file.insert(state.records.value(name).toMap());
                files.append(file);
            }
            for (const auto &row : rows) if (!row.toMap()["available"].toBool()) files.append(row);
            card["files"] = files;
        }
        result.append(card);
    }
    return result;
}
