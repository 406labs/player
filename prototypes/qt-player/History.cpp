#include "History.h"
#include "PlaybackStore.h"
#include <QCollator>
#include <QDateTime>
#include <QDesktopServices>
#include <QFile>
#include <QElapsedTimer>
#include <QProcess>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSettings>
#include <QUrl>
#include <QtConcurrentRun>
#include <algorithm>
#include <atomic>

namespace {
constexpr int limit = 50;
constexpr auto key = "history/recent";

class StillResponse final : public QQuickImageResponse {
public:
    QQuickTextureFactory *textureFactory() const override {
        return QQuickTextureFactory::textureFactoryForImage(frame);
    }
    void cancel() override { cancelled = true; }
    void extract(const QString &id, QCache<QString, QImage> &frames, QCache<QString, bool> &failures) {
        // Transparent placeholder for audio-only, missing or undecodable media.
        frame = QImage(1, 1, QImage::Format_RGBA8888);
        frame.fill(Qt::transparent);
        if (cancelled) return;
        const auto path = QString::fromUtf8(QByteArray::fromBase64(id.section('/', 1).toLatin1(), QByteArray::Base64UrlEncoding));
        const QFileInfo info(path);
        if (!info.isAbsolute() || !info.isFile() || !info.isReadable()) return;
        const auto cacheKey = id + ":" + QString::number(info.size()) + ":" + QString::number(info.lastModified().toMSecsSinceEpoch());
        if (auto *hit = frames.object(cacheKey)) {
            frame = *hit;
            return;
        }
        if (cancelled || failures.contains(cacheKey)) return;
        QProcess decoder;
        decoder.setStandardErrorFile(QProcess::nullDevice());
        QElapsedTimer elapsed;
        elapsed.start();
        decoder.start("ffmpeg", {"-nostdin", "-v", "error", "-threads", "1", "-filter_threads", "1",
            "-ss", id.section('/', 0, 0), "-i", path, "-map", "0:v:0", "-frames:v", "1",
            "-vf", "scale=448:300:force_original_aspect_ratio=decrease", "-f", "image2pipe",
            "-c:v", "mjpeg", "-threads", "1", "pipe:1"});
        while (decoder.state() != QProcess::NotRunning && !decoder.waitForFinished(60)) {
            if (cancelled || elapsed.elapsed() >= 4000) {
                decoder.kill();
                decoder.waitForFinished();
                break;
            }
        }
        if (cancelled) return;
        const auto image = QImage::fromData(decoder.readAllStandardOutput(), "JPEG");
        if (image.isNull()) {
            failures.insert(cacheKey, new bool(true));
            return;
        }
        frame = image;
        frames.insert(cacheKey, new QImage(image), int(image.sizeInBytes()));
    }
private:
    std::atomic_bool cancelled{false};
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
    return {{"percent", percent}, {"status", status}, {"watched", record.watched()}};
}

QVariantMap readRecords(const QDir &dir, const QStringList &files) {
    QVariantMap result;
    PlaybackStore store;
    for (const auto &name : files) {
        const auto record = store.load(dir.filePath(name));
        if (record.duration > 0) result.insert(name, summary(record.position, record.duration));
    }
    return result;
}

QString normalize(const QString &text) {
    static const QRegularExpression punctuation(R"([^\p{L}\p{N}\s])");
    return text.normalized(QString::NormalizationForm_D).toCaseFolded().remove(punctuation).simplified();
}
}

QQuickImageResponse *HistoryStills::requestImageResponse(const QString &id, const QSize &) {
    auto *response = new StillResponse;
    pool.start([this, id, response] {
        response->extract(id, frames, failures);
        emit response->finished();
    });
    return response;
}

History::History() {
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
    auto rows = document.array().toVariantList();
    std::stable_sort(rows.begin(), rows.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap()["lastPlayed"].toDouble() > b.toMap()["lastPlayed"].toDouble();
    });
    QSet<QString> seen;
    for (const auto &row : rows) {
        auto data = row.toMap();
        const auto url = data["url"].toUrl();
        if (!url.isLocalFile() || !QDir::isAbsolutePath(url.toLocalFile())) continue;
        const auto path = QDir::cleanPath(url.toLocalFile());
        if (seen.contains(path)) continue;
        seen.insert(path);
        entries.append(QVariantMap{{"path", path}, {"position", qMax(0., data["position"].toDouble())},
            {"duration", qMax(0., data["duration"].toDouble())}, {"chapter", data["chapterTitle"].toString()},
            {"bookmarks", data["bookmarkCount"].toInt()}, {"date", data["lastPlayed"].toLongLong() + 978307200}});
        if (entries.size() == limit) break;
    }
    persist();
}

bool History::supportsMedia(const QFileInfo &info) {
    static const auto types = QStringLiteral("mkv mp4 m4v mov avi webm mpg mpeg ts m2ts wmv flv ogv mp3 m4a aac flac wav aiff ogg opus").split(' ');
    return types.contains(info.suffix().toLower());
}

QStringList History::folderFiles(const QDir &directory) {
    QStringList files;
    for (const auto &entry : directory.entryInfoList(QDir::Files | QDir::Readable, QDir::Unsorted))
        if (supportsMedia(entry)) files.append(entry.fileName());
    QCollator order(QLocale().language() == QLocale::C ? QLocale(QLocale::English) : QLocale());
    order.setNumericMode(true);
    order.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(files.begin(), files.end(), [&](const QString &a, const QString &b) {
        const int cmp = order.compare(a, b);
        return cmp ? cmp < 0 : a < b;
    });
    return files;
}

void History::persist() {
    QSettings().setValue(key, QJsonDocument(QJsonArray::fromVariantList(entries)).toJson(QJsonDocument::Compact));
    emit changed();
}

void History::opened(const QString &path, double duration, int bookmarkCount, const QString &chapter) {
    double position = 0;
    for (int i = 0; i < entries.size(); ++i)
        if (entries[i].toMap()["path"] == path) {
            position = entries.takeAt(i).toMap()["position"].toDouble();
            break;
        }
    entries.prepend(QVariantMap{{"path", path}, {"duration", duration}, {"position", position},
        {"bookmarks", bookmarkCount}, {"chapter", chapter}, {"date", QDateTime::currentSecsSinceEpoch()}});
    if (entries.size() > limit) entries.removeLast();
    folders.clear();
    activeFolder = QFileInfo(path).absolutePath();
    ++episodeRevision;
    episodeRecords.clear();
    status.clear();
    emit folderChanged();
    persist();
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
    entries.removeIf([&](const QVariant &row) { return row.toMap()["path"] == path; });
    persist();
}

void History::removeFolder(const QString &folder) {
    entries.removeIf([&](const QVariant &row) { return QFileInfo(row.toMap()["path"].toString()).absolutePath() == folder; });
    folders.remove(folder);
    persist();
}

void History::clear() {
    entries.clear();
    folders.clear();
    persist();
}

bool History::reveal(const QString &folder) const {
    return QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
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

void History::expand(const QString &folder, bool expanded) {
    folders[folder].expanded = expanded;
    if (expanded) scan(folder);
    emit changed();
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
        const bool expanded = it->expanded;
        it.value() = job->result();
        it->expanded = expanded;
        emit changed();
    });
    job->setFuture(QtConcurrent::run([dir = QDir(folder), result = state]() mutable {
        result.readable = dir.isReadable();
        result.files = folderFiles(dir);
        if (result.expanded) result.records = readRecords(dir, result.files);
        result.loading = false;
        return result;
    }));
}

QVariantList History::groups() const {
    QStringList order;
    QHash<QString, QVariantList> byFolder;
    for (const auto &entry : entries) {
        auto row = entry.toMap();
        const QFileInfo file(row["path"].toString());
        const auto folder = file.absolutePath();
        if (!byFolder.contains(folder)) order.append(folder);
        row["name"] = file.fileName();
        row["title"] = file.completeBaseName();
        row.insert(summary(row["position"].toDouble(), row["duration"].toDouble()));
        row["recent"] = true;
        const auto date = QDateTime::fromSecsSinceEpoch(row["date"].toLongLong()).date();
        const auto days = date.daysTo(QDate::currentDate());
        row["when"] = days == 0 ? tr("Today") : days == 1 ? tr("Yesterday") : QLocale().toString(date, QLocale::ShortFormat);
        byFolder[folder].append(row);
    }
    QVariantList result;
    for (const auto &folder : order) {
        const auto state = folders.value(folder);
        auto rows = byFolder.value(folder);
        const QDir dir(folder);
        QHash<QString, QVariantMap> recent;
        for (auto &value : rows) {
            auto row = value.toMap();
            const auto name = row["name"].toString();
            row["available"] = state.files.contains(name);
            recent.insert(name, row);
            value = row;
        }
        auto card = rows.first().toMap();
        const int index = state.files.indexOf(card["name"].toString());
        card["folder"] = folder;
        card["show"] = dir.dirName();
        card["expanded"] = state.expanded;
        card["loading"] = state.loading;
        card["readable"] = state.readable;
        const double position = card["position"].toDouble();
        const double sample = position > 1 && !card["watched"].toBool() ? position : card["duration"].toDouble() * .3;
        const auto encoded = card["path"].toString().toUtf8().toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
        card["still"] = QStringLiteral("image://history/%1/%2").arg(qint64(sample)).arg(QString::fromLatin1(encoded));
        card["next"] = index >= 0 && index + 1 < state.files.size() ? dir.filePath(state.files.at(index + 1)) : QString();
        card["history"] = rows;
        if (state.expanded) {
            QVariantList files;
            for (const auto &name : state.files) {
                auto file = recent.value(name, {{"name", name}, {"path", dir.filePath(name)}, {"recent", false},
                    {"available", true}, {"status", tr("Not started")}, {"percent", 0}});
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
