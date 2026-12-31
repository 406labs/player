#include "PlaybackStore.h"
#include "TranscriptionLanguage.h"
#include "Volumes.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMap>
#include <QRegularExpression>
#include <QSettings>
#include <QStorageInfo>
#include <QStringDecoder>
#include <QTemporaryFile>
#include <algorithm>
#include <cmath>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#else
#include <sys/stat.h>
#endif
#if defined(Q_OS_MACOS) || defined(Q_OS_LINUX)
#include <sys/xattr.h>
#endif
#ifdef Q_OS_MACOS
#include <CoreFoundation/CoreFoundation.h>
#endif

namespace {
QString digest(const QString &value) {
    return QString::fromLatin1(QCryptographicHash::hash(value.toUtf8(), QCryptographicHash::Sha256).toHex());
}

// Prefer an ID that survives renames and same-volume moves. Include creation time
// where available so reusing an inode doesn't resurrect a deleted file's progress.
// The first ID is current. The second is how earlier versions named the same file.
QStringList identities(const QString &path) {
#ifdef Q_OS_WIN
    const auto native = QDir::toNativeSeparators(path);
    HANDLE handle = CreateFileW(reinterpret_cast<LPCWSTR>(native.utf16()), 0,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (handle != INVALID_HANDLE_VALUE) {
        BY_HANDLE_FILE_INFORMATION info{};
        bool valid = GetFileInformationByHandle(handle, &info);
        CloseHandle(handle);
        if (valid && (info.nFileIndexHigh || info.nFileIndexLow))
            return {QString("win:%1:%2:%3:%4:%5").arg(info.dwVolumeSerialNumber)
                .arg(info.nFileIndexHigh).arg(info.nFileIndexLow)
                .arg(info.ftCreationTime.dwHighDateTime).arg(info.ftCreationTime.dwLowDateTime)};
    }
#else
    struct stat info{};
    if (::stat(QFile::encodeName(path).constData(), &info) == 0 && info.st_ino) {
        const auto birth = QFileInfo(path).birthTime();
        const auto file = QString("%1:%2").arg(info.st_ino).arg(birth.isValid() ? birth.toMSecsSinceEpoch() : 0);
        const auto mount = QString("unix:%1:").arg(info.st_dev) + file;
        // The device number can change each time a drive or share is mounted.
        const auto volume = stableVolumeId(path);
        if (volume.isEmpty()) return {mount};
#ifdef Q_OS_LINUX
        // Linux numbers FAT and exFAT files anew on each mount. Their place on the drive lasts
        // longer, and the creation time keeps a replacement file from inheriting the record.
        const QStorageInfo storage(path);
        const auto type = storage.fileSystemType();
        if (type == "vfat" || type == "exfat" || type == "msdos")
            return {"volume:" + volume + ":path:" + QDir(storage.rootPath()).relativeFilePath(QFileInfo(path).absoluteFilePath())
                        + ":" + QString::number(birth.isValid() ? birth.toMSecsSinceEpoch() : 0), mount};
#endif
        return {"volume:" + volume + ":" + file, mount};
    }
#endif
    return {QFileInfo(path).absoluteFilePath()};
}

#ifdef Q_OS_MACOS
// RecordStore hashes the textual description of Foundation's resource IDs.
// CFCopyDescription includes process-specific addresses, unlike NSData.description.
QString resourceId(CFURLRef url, CFStringRef property) {
    CFTypeRef value = nullptr;
    if (!CFURLCopyResourcePropertyForKey(url, property, &value, nullptr) || !value) return {};
    QString description;
    if (CFGetTypeID(value) == CFDataGetTypeID()) {
        const auto bytes = static_cast<CFDataRef>(value);
        const auto size = CFDataGetLength(bytes);
        const auto data = QByteArray::fromRawData(reinterpret_cast<const char *>(CFDataGetBytePtr(bytes)), size);
        description = QString("{length = %1, bytes = 0x%2}").arg(size).arg(QString::fromLatin1(data.toHex()));
    }
    CFRelease(value);
    return description;
}

QString swiftIdentity(const QString &path) {
    const auto bytes = QFile::encodeName(path);
    auto url = CFURLCreateFromFileSystemRepresentation(nullptr,
        reinterpret_cast<const UInt8 *>(bytes.constData()), bytes.size(), false);
    if (!url) return {};
    const auto volume = resourceId(url, kCFURLVolumeIdentifierKey);
    const auto file = resourceId(url, kCFURLFileResourceIdentifierKey);
    CFRelease(url);
    return volume.isEmpty() || file.isEmpty() ? QString() : volume + ":" + file;
}
#endif

QJsonObject decode(const QByteArray &bytes) {
    const auto data = QJsonDocument::fromJson(bytes).object();
    if (data.value("version").toInt() != 1 || !data.value("position").isDouble() ||
        !data.value("duration").isDouble() || !data.value("externalSubtitles").isArray() ||
        !data.value("syncByTrack").isObject()) return {};
    // A second subtitle that can't be read is left out, keeping the rest of the record.
    for (const auto &field : {"audioKey", "subtitleKey"}) {
        const auto value = data.value(field);
        if (!value.isUndefined() && !value.isNull() && !value.isString()) return {};
    }
    const auto audio = data.value("audioDelayByTrack"), marks = data.value("bookmarks");
    if (!audio.isUndefined() && !audio.isNull() && !audio.isObject()) return {};
    if (!marks.isUndefined() && !marks.isNull() && !marks.isArray()) return {};
    for (const auto &path : data.value("externalSubtitles").toArray())
        if (!path.isString()) return {};
    for (const auto &delay : data.value("audioDelayByTrack").toObject())
        if (!delay.isDouble()) return {};
    for (const auto &value : data.value("syncByTrack").toObject()) {
        const auto sync = value.toObject();
        const double rate = sync.value("rate").toDouble();
        if (!sync.value("offset").isDouble() || rate < 0.1 || rate > 10) return {};
        const auto shifts = sync.value("shifts");
        if (!shifts.isUndefined() && !shifts.isNull() && !shifts.isArray()) return {};
        for (const QJsonValue shift : shifts.toArray())
            if (!shift["start"].isDouble() || !shift["offset"].isDouble()) return {};
    }
    return data;
}

QVariantList orderedBookmarks(const QJsonArray &items) {
    // As in BookmarkList, the first entry within 100 ms wins.
    QMap<double, QVariant> ordered;
    for (const auto &value : items) {
        auto item = value.toObject();
        const double time = item.value("time").toDouble(-1);
        if (time < 0) continue;
        const auto next = ordered.lowerBound(time);
        if (next != ordered.end() && next.key() - time < .1) continue;
        if (next != ordered.begin() && time - std::prev(next).key() < .1) continue;
        const auto label = item.value("label").toString().simplified();
        if (label.isEmpty()) item.remove("label");
        else item.insert("label", label.size() > 80 ? label.left(79).trimmed() + QChar(0x2026) : label);
        ordered.insert(time, item.toVariantMap());
    }
    return ordered.values();
}

#if defined(Q_OS_MACOS) || defined(Q_OS_LINUX)
QJsonObject attribute(const QString &path, const char *name) {
    const auto encoded = QFile::encodeName(path);
    auto read = [&](char *buffer, size_t size) {
#ifdef Q_OS_MACOS
        return getxattr(encoded.constData(), name, buffer, size, 0, 0);
#else
        return getxattr(encoded.constData(), name, buffer, size);
#endif
    };
    const auto length = read(nullptr, 0);
    if (length <= 0 || length > 1048576) return {};
    QByteArray bytes(length, Qt::Uninitialized);
    if (read(bytes.data(), length) != length) return {};
    return decode(bytes);
}
#endif

QJsonObject imported(const QString &path, const QSettings &settings) {
    const auto folder = qEnvironmentVariable("PLAYER_QT_IMPORT_PLAYBACK");
    const bool persisted = settings.value("swiftRecords/available", false).toBool();
    if (!persisted && folder.isEmpty()) return {};
    QStringList ids;
#ifdef Q_OS_MACOS
    const auto macId = swiftIdentity(path);
    if (!macId.isEmpty()) ids << macId;
#endif
    ids << QFileInfo(path).absoluteFilePath();
    // Swift names its records by resource ID, including for files outside recent
    // history. Resolve the ID when the volume is mounted and the file is opened.
    if (persisted && !settings.contains("resume/" + digest(path))) {
        for (const auto &id : ids) {
            const auto bytes = settings.value("swiftRecords/" + digest(id)).toByteArray();
            if (!bytes.isEmpty()) return decode(bytes);
        }
    }
    if (folder.isEmpty() || !QFileInfo(folder).isDir()) return {};
    const QDir copies(folder);
    for (const auto &id : ids) {
        QFile json(copies.filePath(digest(id) + ".json"));
        if (json.open(QIODevice::ReadOnly)) {
            const auto record = decode(json.readAll());
            if (!record.isEmpty()) return record;
        }
    }
    // Never inspect the original media's attributes. Only accept copied media
    // inside the explicitly supplied directory, even when given a symlink.
#if defined(Q_OS_MACOS) || defined(Q_OS_LINUX)
    const auto root = copies.canonicalPath();
    const auto file = QFileInfo(path).canonicalFilePath();
    if (root.isEmpty() || !file.startsWith(root + "/")) return {};
#ifdef Q_OS_MACOS
    const auto record = attribute(file, "com.406labs.player.playback");
    return record.isEmpty() ? attribute(file, "com.carlos.player.playback") : record;
#else
    return attribute(file, "user.406labs.player.playback");
#endif
#else
    return {};
#endif
}

int watchPercent(double seconds, double length) {
    if (!std::isfinite(seconds) || !std::isfinite(length) || seconds < 0 || length <= 0) return 0;
    const int percent = int(std::min(1., seconds / length) * 100);
    return percent > 0 && length - seconds <= 5 ? 100 : percent;
}
}

double earliestEnd(double length) {
    return length - std::max(5., length * .02);
}

bool endedEarly(double seconds, double length) {
    return seconds < earliestEnd(length);
}

int PlaybackRecord::percent() const {
    return watchPercent(position, duration);
}

void PlaybackRecord::updateProgress(double seconds, double length) {
    if (!watchPercent(seconds, length)) return;
    position = seconds;
    duration = length;
    legacyResume = 0;
}

double PlaybackRecord::resumePosition() const {
    if (duration == 0 && std::isfinite(legacyResume) && legacyResume >= 1) return legacyResume;
    return std::isfinite(position) && std::isfinite(duration) && position >= 1 && duration - position > 5
        ? position : 0;
}

double PlaybackRecord::delay(bool audio, const QString &key) const {
    if (audio) return data.value("audioDelayByTrack").toObject().value(key).toDouble();
    return data.value("syncByTrack").toObject().value(key).toObject().value("offset").toDouble();
}

double PlaybackRecord::subtitleRate(const QString &key) const {
    return data.value("syncByTrack").toObject().value(key).toObject().value("rate").toDouble(1.);
}

double SubtitleTiming::shift(double cueStart) const {
    double sum = 0;
    for (auto it = shifts.cbegin(); it != shifts.cend() && it.key() <= cueStart; ++it) sum += it.value();
    return sum;
}

double SubtitleTiming::videoTime(double subtitleTime, double cueStart) const {
    // Both edges use the original start, including cues spanning a correction boundary.
    return subtitleTime * rate + offset + shift(cueStart);
}

void SubtitleTiming::shiftFollowing(double start, double delta) {
    if (!std::isfinite(start) || !std::isfinite(delta)) return;
    const double combined = shifts.value(start) + delta;
    if (std::abs(combined) < .000001) shifts.remove(start);
    else if (std::isfinite(combined)) shifts[start] = combined;
}

bool SubtitleTiming::match(double firstCue, double firstVideo, double secondCue, double secondVideo) {
    if (std::abs(secondCue - firstCue) <= 1) return false;
    const double first = firstVideo - shift(firstCue);
    const double slope = (secondVideo - shift(secondCue) - first) / (secondCue - firstCue);
    const double intercept = first - firstCue * slope;
    if (!std::isfinite(intercept) || !std::isfinite(slope) || slope < .1 || slope > 10) return false;
    rate = slope;
    offset = intercept;
    return true;
}

bool SubtitleTiming::isSrtSidecar(const QVariantMap &track) {
    const auto path = track.value("external").toString();
    if (path.isEmpty()) return false;
    auto codec = track.value("codec").toString().toLower();
    if (codec.isEmpty()) codec = QFileInfo(path).suffix().toLower();
    return codec == "subrip" || codec == "srt";
}

QString SubtitleTiming::decoded(const QByteArray &source) {
    if (source.startsWith("\xFF\xFE") || source.startsWith("\xFE\xFF")) return QStringDecoder(QStringDecoder::Utf16).decode(source);
    if (source.isValidUtf8()) return QString::fromUtf8(source);
    // Match the Mac player's Windows-1252 fallback even on Qt builds without ICU.
    // Only bytes 0x80–0x9F differ from Latin-1. Preserve unassigned bytes.
    static constexpr char16_t western[] =
        u"€\u0081‚ƒ„…†‡ˆ‰Š‹Œ\u008DŽ\u008F"
        u"\u0090‘’“”•–—˜™š›œ\u009DžŸ";
    auto text = QString::fromLatin1(source);
    for (auto &ch : text) {
        const auto code = ch.unicode();
        if (code >= 0x80 && code <= 0x9f) ch = QChar(western[code - 0x80]);
    }
    return text;
}

QList<SubtitleCue> SubtitleTiming::parseSrt(const QByteArray &source) {
    static const QRegularExpression separator(R"(\n[ \t]*\n+)");
    static const QRegularExpression pattern(
        R"((?:^|\n)[ \t]*(?:(\d{1,5}):)?([0-5]?\d):([0-5]?\d)(?:[.,](\d+))?[ \t]*-->[ \t]*(?:(\d{1,5}):)?([0-5]?\d):([0-5]?\d)(?:[.,](\d+))?[^\n]*\n)");
    const auto blocks = decoded(source).replace("\r\n", "\n").replace('\r', '\n').split(separator, Qt::SkipEmptyParts);
    QList<SubtitleCue> cues;
    for (const auto &block : blocks) {
        const auto m = pattern.match(block);
        if (!m.hasMatch()) continue;
        const auto stamp = [&m](int group) {
            return m.captured(group).toInt() * 3600. + m.captured(group+1).toInt() * 60. +
                m.captured(group+2).toInt() + ("0." + m.captured(group+3)).toDouble();
        };
        auto cue = SubtitleCue{stamp(1), stamp(5), block.mid(m.capturedEnd()).trimmed()};
        if (cue.end > cue.start && !cue.text.isEmpty()) cues.append(cue);
    }
    return cues;
}

// FFmpeg normalizes ASS/SSA to standard ASS event columns. Preserve dialogue
// text, styles and override tags when generating an adjusted track.
QByteArray SubtitleTiming::styledSource(const QByteArray &ass, const SubtitleTiming *timing) {
    QStringList output;
    const auto lines = QString::fromUtf8(ass).remove('\r').split('\n');
    const auto seconds = [](const QString &stamp) {
        const auto fields = stamp.split(':');
        return fields.size() == 3 ? fields[0].toDouble() * 3600 + fields[1].toDouble() * 60 + fields[2].toDouble() : -1.;
    };
    auto format = [](double t) {
        const auto cs = qRound64(t * 100.);
        return QString::asprintf("%lld:%02lld:%02lld.%02lld", cs / 360000, cs / 6000 % 60, cs / 100 % 60, cs % 100);
    };
    int count = 0;
    for (const auto &line : lines) {
        if (!line.startsWith("Dialogue:")) {
            if (timing) output << line;
            continue;
        }
        auto fields = line.split(',');
        if (fields.size() < 10) continue;
        const auto start = seconds(fields[1]), end = seconds(fields[2]);
        if (start < 0 || end <= start) continue;
        if (!timing) {
            // A drawing runs from a \p1 or higher to \p0 or the end of the line. Its commands aren't words, so they go with
            // the tags, and dialogue after it stays.
            const auto dialogue = fields.mid(9).join(',');
            static const QRegularExpression block(R"(\{[^}]*\})"), scale(R"(\\p(\d+))");
            QString text;
            bool drawing = false;
            qsizetype from = 0;
            for (auto it = block.globalMatch(dialogue); it.hasNext();) {
                const auto tag = it.next();
                if (!drawing) text += dialogue.mid(from, tag.capturedStart() - from);
                for (auto p = scale.globalMatch(tag.captured()); p.hasNext();) drawing = p.next().captured(1).toInt() > 0;
                from = tag.capturedEnd();
            }
            if (!drawing) text += dialogue.mid(from);
            text.replace("\\N", "\n").replace("\\n", "\n").replace("\\h", " ");
            if (text.trimmed().isEmpty()) continue;
            output << QString::number(++count) << fields[1] + " --> " + fields[2] << text << "";
        } else {
            const double a = qMax(0., timing->videoTime(start, start));
            const double b = timing->videoTime(end, start);
            if (b <= 0 || b > 360000000 || !std::isfinite(b) || !std::isfinite(a)) continue;
            fields[1] = format(a); fields[2] = format(qMax(a + .01, b));
            if (timing->rate != 1) {
                const auto dialogue = fields.mid(9).join(',');
                fields.resize(9);
                fields << SubtitleTiming::scaleEffects(dialogue, timing->rate);
            }
            output << fields.join(',');
            ++count;
        }
    }
    return count ? output.join('\n').toUtf8() : QByteArray{};
}

QByteArray SubtitleTiming::retimeSrt(const QByteArray &source, double start, double end) const {
    return renderSrt(parseSrt(source), start, end);
}

QByteArray SubtitleTiming::renderSrt(const QList<SubtitleCue> &cues, double start, double end) const {
    QList<SubtitleCue> result;
    for (auto cue : cues) {
        const double lower = qMax(start, videoTime(cue.start, cue.start));
        const double upper = qMin(end, videoTime(cue.end, cue.start));
        if (!(upper > lower) || upper - start > 360000000) continue;
        if (qRound64((upper - start) * 1000) <= qRound64((lower - start) * 1000)) continue;
        result.append({lower - start, upper - start, cue.text});
    }
    std::stable_sort(result.begin(), result.end(), [](const auto &a, const auto &b) { return a.start < b.start; });
    const auto stamp = [](double seconds) {
        const auto ms = qRound64(seconds * 1000);
        return QString::asprintf("%02lld:%02lld:%02lld,%03lld", ms / 3600000, ms / 60000 % 60, ms / 1000 % 60, ms % 1000);
    };
    QString output;
    int index = 0;
    for (const auto &cue : result)
        output += QString::number(++index) + '\n' + stamp(cue.start) + " --> " + stamp(cue.end) + '\n' + cue.text + "\n\n";
    return output.toUtf8();
}

// Scale only timing arguments inside override blocks, leaving coordinates, colours and plain text alone.
QString SubtitleTiming::scaleEffects(const QString &text, double rate) {
    static const QRegularExpression block(R"(\{[^}]*\})");
    static const QRegularExpression command(
        R"(\\(?:k|K|kf|ko|kt)(\d+)|\\fad\((\d+),(\d+)\)|)"
        R"(\\fade\([^,]+,[^,]+,[^,]+,(\d+),(\d+),(\d+),(\d+)\)|)"
        R"(\\move\([^,]+,[^,]+,[^,]+,[^,]+,(\d+),(\d+)\)|\\t\((\d+),(\d+),)");
    QString output;
    qsizetype copied = 0;
    auto blocks = block.globalMatch(text);
    while (blocks.hasNext()) {
        const auto part = blocks.next();
        auto tags = command.globalMatch(part.captured());
        while (tags.hasNext()) {
            const auto tag = tags.next();
            for (int i = 1; i <= tag.lastCapturedIndex(); ++i) {
                if (tag.capturedStart(i) < 0) continue;
                bool valid;
                const auto duration = tag.captured(i).toUInt(&valid);
                if (!valid) continue;
                const auto start = part.capturedStart() + tag.capturedStart(i);
                output += text.mid(copied, start - copied) + QString::number(qRound64(duration * rate));
                copied = part.capturedStart() + tag.capturedEnd(i);
            }
        }
    }
    return output + text.mid(copied);
}

QByteArray SubtitleTiming::retimeAss(const QByteArray &source, double start, double end) const {
    const auto seconds = [](const QString &stamp) {
        const auto fields = stamp.split(':');
        return fields.size() == 3 ? fields[0].toDouble() * 3600 + fields[1].toDouble() * 60 + fields[2].toDouble() : -1.;
    };
    const auto stamp = [](double time) {
        const auto cs = qRound64(time * 100);
        return QString::asprintf("%lld:%02lld:%02lld.%02lld", cs / 360000, cs / 6000 % 60, cs / 100 % 60, cs % 100);
    };
    QStringList output;
    int count = 0;
    for (const auto &line : QString::fromUtf8(source).remove('\r').split('\n')) {
        if (!line.startsWith("Dialogue:")) {
            output << line;
            continue;
        }
        auto fields = line.split(',');
        if (fields.size() < 10) continue;
        const double first = seconds(fields[1]), last = seconds(fields[2]);
        if (first < 0 || last <= first) continue;
        const double lower = qMax(start, videoTime(first, first)), upper = qMin(end, videoTime(last, first));
        if (!(upper > lower) || qRound64((upper - start) * 100) <= qRound64((lower - start) * 100)) continue;
        fields[1] = stamp(lower - start);
        fields[2] = stamp(upper - start);
        if (rate != 1) {
            const auto dialogue = fields.mid(9).join(',');
            fields.resize(9);
            fields << scaleEffects(dialogue, rate);
        }
        output << fields.join(',');
        ++count;
    }
    return count ? output.join('\n').toUtf8() : QByteArray{};
}

SubtitleTiming PlaybackRecord::subtitleTiming(const QString &key) const {
    SubtitleTiming timing;
    timing.offset = delay(false, key);
    timing.rate = subtitleRate(key);
    const auto sync = data.value("syncByTrack").toObject().value(key).toObject();
    for (const QJsonValue shift : sync.value("shifts").toArray())
        timing.shiftFollowing(shift["start"].toDouble(), shift["offset"].toDouble());
    return timing;
}

SubtitleTiming PlaybackRecord::embeddedTiming(int stream) const {
    const auto tracks = data.value("syncByTrack").toObject();
    const auto name = QString("embedded:%1:").arg(stream);
    for (auto it = tracks.begin(); it != tracks.end(); ++it)
        if (it.key().startsWith(name)) return subtitleTiming(it.key());
    return {};
}

void PlaybackRecord::setSubtitleTiming(const QString &key, const SubtitleTiming &value) {
    if (key.isEmpty() || key == "off" || !std::isfinite(value.offset) ||
        !std::isfinite(value.rate) || value.rate < .1 || value.rate > 10) return;
    auto tracks = data.value("syncByTrack").toObject();
    auto sync = tracks.value(key).toObject();
    QJsonArray shifts;
    for (auto it = value.shifts.cbegin(); it != value.shifts.cend(); ++it) {
        if (!std::isfinite(it.key()) || !std::isfinite(it.value())) return;
        shifts.append(QJsonObject{{"start", it.key()}, {"offset", it.value()}});
    }
    sync.insert("offset", value.offset);
    sync.insert("rate", value.rate);
    sync.insert("shifts", shifts);
    tracks.insert(key, sync);
    data.insert("syncByTrack", tracks);
}

void PlaybackRecord::setDelay(bool audio, const QString &key, double seconds) {
    if (key.isEmpty() || key == "off" || !std::isfinite(seconds)) return;
    if (audio) {
        auto delays = data.value("audioDelayByTrack").toObject();
        delays.insert(key, seconds);
        data.insert("audioDelayByTrack", delays);
    } else {
        auto tracks = data.value("syncByTrack").toObject();
        auto sync = tracks.value(key).toObject();
        sync.insert("offset", seconds);
        sync.insert("rate", subtitleRate(key));
        tracks.insert(key, sync);
        data.insert("syncByTrack", tracks);
    }
}

QString GeneratedSubtitle::writeCopy(const QString &folder, const QString &media, const QByteArray &srt) const {
    const QDir dir(folder);
    QTemporaryFile staged(dir.filePath(".player-XXXXXX"));
    // Linux may use an unnamed inode. Give it a name while open so a
    // collision can be retried on Qt versions that close it on rename.
    if (!staged.open() || staged.fileName().isEmpty() || staged.write(srt) != srt.size() || !staged.flush()) return {};
    staged.close();
    const auto base = QFileInfo(media).completeBaseName() + (translatedFrom.isEmpty() ? ".Transcribed" : ".Translated");
    for (int i = 1; i <= 1000; ++i) {
        const auto suffix = i == 1 ? QString() : QString(" (%1)").arg(i);
        const auto destination = dir.filePath(base + suffix + "." + language + ".srt");
        if (QFileInfo::exists(destination)) continue;
        // Same-volume, no-replace rename. A concurrent writer can win the
        // name between checking it and publishing our copy.
        if (staged.rename(destination)) {
            staged.setAutoRemove(false);
            return QFileInfo(destination).canonicalFilePath();
        }
        const QFileInfo collision(destination);
        if (!collision.exists() && !collision.isSymLink()) return {};
    }
    return {};
}

std::optional<GeneratedSubtitle> GeneratedSubtitle::copyTo(const QString &folder, const QString &media) const {
    const auto bytes = read(cache);
    if (bytes.isEmpty() || !current(media)) return {};
    auto copy = *this;
    copy.path = folder.isEmpty() ? QString() : writeCopy(folder, media, bytes);
    return copy;
}

QStringList GeneratedSubtitle::languages() const {
    QStringList result;
    for (const auto &part : parts) if (!result.contains(part.language)) result << part.language;
    result.sort();
    return QStringList{language} + result;
}

QString GeneratedSubtitle::languageAt(int start, int end) const {
    QMap<QString, int> spoken{{language, end - start}};
    for (const auto &part : parts) {
        const int shared = std::max(0, std::min(end, part.end) - std::max(start, part.start));
        spoken[part.language] += shared;
        spoken[language] -= shared;
    }
    auto most = spoken.constFind(language);
    for (auto it = spoken.constBegin(); it != spoken.constEnd(); ++it) if (it.value() > most.value()) most = it;
    return most.key();
}

QJsonArray GeneratedSubtitle::pack(const QList<Part> &parts) {
    QJsonArray result;
    for (const auto &part : parts) result.append(QJsonArray{part.start, part.end, part.language});
    return result;
}

QList<GeneratedSubtitle::Part> GeneratedSubtitle::unpack(const QJsonArray &parts) {
    QList<Part> result;
    for (const auto &entry : parts) {
        const auto fields = entry.toArray();
        const Part part{fields.at(0).toInt(-1), fields.at(1).toInt(), fields.at(2).toString()};
        if (part.start >= 0 && part.end > part.start && TranscriptionLanguage::codes().contains(part.language)) result << part;
    }
    return result;
}

QString GeneratedSubtitle::title() const {
    using TranscriptionLanguage::name;
    const auto tr = [](const char *text) { return QCoreApplication::translate("GeneratedSubtitle", text); };
    if (translatedFrom == "auto") return tr("%1 · Translated").arg(name(language));
    auto spoken = name(translatedFrom.isEmpty() ? language : translatedFrom);
    for (int i = 0; i < others.size(); ++i)
        spoken = (i + 1 == others.size() ? tr("%1 and %2") : tr("%1, %2")).arg(spoken, name(others[i]));
    if (!translatedFrom.isEmpty()) return tr("%1 · Translated from %2").arg(name(language), spoken);
    return (enhanced ? tr("%1 · Transcribed with extra pass") : tr("%1 · Transcribed")).arg(spoken);
}

QString GeneratedSubtitle::fingerprint(const QString &video, const QString &externalAudio) {
    QJsonArray inputs;
    for (const auto &path : externalAudio.isEmpty() ? QStringList{video} : QStringList{video, externalAudio}) {
        const QFileInfo info(path);
        if (!info.isFile() || !info.isReadable()) return {};
        inputs.append(QJsonArray{info.canonicalFilePath(), info.size(), info.lastModified().toMSecsSinceEpoch()});
    }
    return digest(QString::fromUtf8(QJsonDocument(inputs).toJson(QJsonDocument::Compact)));
}

bool GeneratedSubtitle::current(const QString &video) const {
    return !source.isEmpty() && source == fingerprint(video, externalAudio);
}

QByteArray GeneratedSubtitle::read(const QString &file) const {
    QFile input(file);
    if (!QFileInfo(file).isAbsolute() || !input.open(QFile::ReadOnly) || input.size() > 5'000'000) return {};
    const auto bytes = input.read(5'000'001);
    if (bytes.isEmpty() || QCryptographicHash::hash(bytes, QCryptographicHash::Sha256) != sha) return {};
    return bytes;
}

QMap<QString, GeneratedSubtitle> PlaybackRecord::generatedSubtitles() const {
    QMap<QString, GeneratedSubtitle> tracks;
    const auto entries = data.value("generatedSubtitles").toObject();
    for (auto it = entries.begin(); it != entries.end(); ++it) {
        const auto fields = it.value().toObject();
        GeneratedSubtitle entry;
        entry.id = it.key();
        entry.source = fields.value("source").toString();
        entry.externalAudio = fields.value("audio").toString();
        entry.detection = fields.value("detection").toString();
        entry.language = fields.value("language").toString();
        entry.others = fields.value("others").toVariant().toStringList();
        entry.parts = GeneratedSubtitle::unpack(fields.value("parts").toArray());
        entry.translatedFrom = fields.value("translatedFrom").toString();
        entry.path = fields.value("path").toString();
        entry.cache = fields.value("cache").toString();
        entry.sha = QByteArray::fromHex(fields.value("sha").toString().toLatin1());
        entry.enhanced = fields.value("enhanced").toBool();
        entry.warning = fields.value("warning").toBool();
        if (!entry.path.isEmpty() && entry.sha.size() == 32) tracks.insert(entry.id, entry);
    }
    return tracks;
}

void PlaybackRecord::rememberGenerated(const GeneratedSubtitle &track) {
    auto entries = data.value("generatedSubtitles").toObject();
    const auto previous = entries.value(track.id).toObject().value("path").toString();
    if (!previous.isEmpty() && previous != track.path) {
        const auto oldKey = PlaybackStore::trackKey(false, 0, -1, {}, {}, {}, previous);
        const auto newKey = PlaybackStore::trackKey(false, 0, -1, {}, {}, {}, track.path);
        auto sync = data.value("syncByTrack").toObject();
        if (sync.contains(oldKey)) {
            sync.insert(newKey, sync.take(oldKey));
            data.insert("syncByTrack", sync);
        }
        if (subtitleKey == oldKey) subtitleKey = newKey;
        if (secondSubtitleKey == oldKey) secondSubtitleKey = newKey;
        externalSubtitles.removeAll(previous);
    }
    if (!externalSubtitles.contains(track.path)) externalSubtitles.append(track.path);
    entries.insert(track.id, QJsonObject{{"path", track.path}, {"cache", track.cache},
        {"sha", QString::fromLatin1(track.sha.toHex())}, {"source", track.source}, {"audio", track.externalAudio},
        {"translatedFrom", track.translatedFrom}, {"detection", track.detection},
        {"language", track.language}, {"others", QJsonArray::fromStringList(track.others)},
        {"parts", GeneratedSubtitle::pack(track.parts)},
        {"enhanced", track.enhanced}, {"warning", track.warning}});
    data.insert("generatedSubtitles", entries);
}

void PlaybackRecord::useCache(const GeneratedSubtitle &track) {
    auto now = generatedSubtitles().value(track.id);
    if (now.path != track.path || now.sha != track.sha) return;
    now.path = now.cache;
    rememberGenerated(now);
}

QString PlaybackStore::trackKey(bool audio, int id, int ffIndex, const QString &codec,
                                const QString &title, const QString &language, const QString &externalFile) {
    if (!externalFile.isEmpty()) return "external:" + QFileInfo(externalFile).absoluteFilePath();
    QStringList parts;
    if (!title.isEmpty()) parts << title;
    if (!language.isEmpty()) parts << language;
    if (parts.isEmpty()) parts << (audio ? "Audio " : "Subtitle ") + QString::number(id);
    return "embedded:" + QString::number(ffIndex < 0 ? id : ffIndex) + ":" + codec + ":" + parts.join(QStringLiteral(" \u00b7 "));
}

QString PlaybackStore::identity(const QString &file) { return digest(identities(file).first()); }

PlaybackRecord PlaybackStore::load(const QString &file) const {
    PlaybackRecord record;
    if (file.isEmpty()) return record;
    QSettings settings;
    record.loadedPath = file;
    const auto ids = identities(file);
    record.storageKey = "playback/" + digest(ids.first());
    auto data = decode(settings.value(record.storageKey).toByteArray());
    for (qsizetype i = 1; data.isEmpty() && i < ids.size(); ++i) {
        const auto earlier = "playback/" + digest(ids.at(i));
        data = decode(settings.value(earlier).toByteArray());
        if (!data.isEmpty()) record.earlierKey = earlier;
    }
    if (data.isEmpty()) data = imported(file, settings);
    if (data.isEmpty()) {
        // Earlier versions only saved a position. Duration is unknown until playback.
        record.legacyResume = settings.value("resume/" + digest(file)).toDouble();
        return record;
    }
    populate(record, data);
    return record;
}

PlaybackRecord PlaybackStore::latest(const PlaybackRecord &record) const {
    const auto data = decode(QSettings().value(record.storageKey).toByteArray());
    if (data.isEmpty()) return record;
    PlaybackRecord saved;
    saved.loadedPath = record.loadedPath;
    saved.storageKey = record.storageKey;
    populate(saved, data);
    return saved;
}

void PlaybackStore::populate(PlaybackRecord &record, const QJsonObject &data) {
    record.data = data;
    record.legacyResume = data.value("legacyResume").toDouble();
    record.position = data.value("position").toDouble();
    record.duration = data.value("duration").toDouble();
    record.audioKey = data.value("audioKey").toString();
    record.subtitleKey = data.value("subtitleKey").toString();
    record.secondSubtitleKey = data.value("secondSubtitleKey").toString();
    record.aspectRatio = data.value("aspectRatio").toString();
    for (const auto &value : data.value("externalSubtitles").toArray())
        record.externalSubtitles << value.toString();
    record.bookmarks = orderedBookmarks(data.value("bookmarks").toArray());
}

QByteArray PlaybackStore::encode(const PlaybackRecord &record) {
    auto data = record.data; // Preserve Swift sync shifts and future fields on round trips.
    data.insert("version", 1);
    data.insert("position", record.position);
    data.insert("duration", record.duration);
    if (record.legacyResume >= 1) data.insert("legacyResume", record.legacyResume);
    else data.remove("legacyResume");
    data.insert("audioKey", record.audioKey.isEmpty() ? QJsonValue::Undefined : QJsonValue(record.audioKey));
    data.insert("subtitleKey", record.subtitleKey.isEmpty() ? QJsonValue::Undefined : QJsonValue(record.subtitleKey));
    data.insert("secondSubtitleKey", record.secondSubtitleKey.isEmpty() ? QJsonValue::Undefined : QJsonValue(record.secondSubtitleKey));
    data.insert("aspectRatio", record.aspectRatio.isEmpty() ? QJsonValue::Undefined : QJsonValue(record.aspectRatio));
    data.insert("externalSubtitles", QJsonArray::fromStringList(record.externalSubtitles));
    data.insert("bookmarks", QJsonArray::fromVariantList(record.bookmarks));
    if (!data.contains("syncByTrack")) data.insert("syncByTrack", QJsonObject{});
    return QJsonDocument(data).toJson(QJsonDocument::Compact);
}

bool PlaybackStore::canRoundTrip(const QByteArray &bytes) {
    auto original = decode(bytes);
    if (original.isEmpty()) return false;
    PlaybackRecord record;
    populate(record, original);
    if (!original.contains("bookmarks")) original.insert("bookmarks", QJsonArray{});
    return decode(encode(record)) == original;
}

bool PlaybackStore::save(const QString &file, const PlaybackRecord &record) const {
    if (file.isEmpty() || !std::isfinite(record.position) || !std::isfinite(record.duration)) return false;
    QSettings settings;
    // A rename or replacement during playback must not redirect the next periodic save.
    const bool loaded = file == record.loadedPath;
    const auto key = loaded ? record.storageKey : "playback/" + digest(identities(file).first());
    settings.setValue(key, encode(record));
    if (loaded && !record.earlierKey.isEmpty()) settings.remove(record.earlierKey);
    settings.sync();
    return settings.status() == QSettings::NoError;
}
