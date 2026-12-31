// Compares Player's own reading with mpv's, and lets go of a drive that doesn't answer.
//   formats, reads, stuck, files       the automatic checks
//   tell today|new FILE...             what mpv says about files, one way
//   speed FILE...                      both ways in turns, in milliseconds
//   soak today|new|shaky MINUTES SEED        plays, jumps, pauses and switches at random
#include "DriveStream.h"
#include "TestWait.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QProcess>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QThread>
#include <QtEndian>
#include <algorithm>
#include <clocale>
#include <cmath>
#include <condition_variable>
#include <mpv/client.h>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <psapi.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#ifdef Q_OS_MACOS
#include <mach/mach.h>
#endif

#define CHECK(test, ...) do { if (!(test)) { qCritical() << "Failure at" << __LINE__ << #test __VA_ARGS__; return 1; } } while (false)

namespace {
bool ffmpeg(const QStringList &args) {
    return QProcess::execute("ffmpeg", QStringList{"-nostdin", "-v", "error", "-y"} + args) == 0;
}
bool write(const QString &path, const QByteArray &data) {
    QFile file(path);
    return file.open(QFile::WriteOnly) && file.write(data) == data.size();
}
QByteArray read(const QString &path) {
    QFile file(path);
    return file.open(QFile::ReadOnly) ? file.readAll() : QByteArray();
}

// One mpv, set up as Player does it, with its files read by mpv itself or by Player.
class Mpv {
public:
    explicit Mpv(bool own, const QList<std::pair<const char *, const char *>> &more = {}) {
        for (const auto &[name, value] : QList<std::pair<const char *, const char *>>{{"vo", "null"}, {"ao", "null"}, {"config", "no"}, {"load-scripts", "no"},
                {"ytdl", "no"}, {"keep-open", "yes"}, {"audio-display", "no"}, {"sub-auto", "fuzzy"}} + more) {
            const int result = mpv_set_option_string(handle.get(), name, value);
            // The AppImage's mpv is built without scripts, so it doesn't have the options for them either.
            const bool forScripts = QByteArrayList{"load-scripts", "ytdl"}.contains(name);
            if (result < 0 && !(forScripts && result == MPV_ERROR_OPTION_NOT_FOUND)) qFatal("mpv has no option %s", name);
        }
        if (mpv_initialize(handle.get()) < 0) qFatal("Can't start mpv");
        if (own && !(files = DriveStream::attach(handle.get()))) qFatal("Can't read files for mpv");
    }
    void command(QByteArrayList words) const {
        std::vector<const char *> args;
        for (const auto &word : words) args.push_back(word.constData());
        args.push_back(nullptr);
        if (mpv_command_async(handle.get(), 0, args.data()) < 0) qFatal("mpv has no command %s", args[0]);
    }
    void set(const char *name, const char *value) const { mpv_set_property_string(handle.get(), name, value); }
    QString get(const char *name) const {
        char *value = mpv_get_property_string(handle.get(), name);
        const auto text = value ? QString::fromUtf8(value) : QString("(none)");
        mpv_free(value);
        return text;
    }
    const mpv_event *next(double seconds) const { return mpv_wait_event(handle.get(), seconds); }
    void drop() const { while (next(0)->event_id != MPV_EVENT_NONE); }

    // The open file, which mpv can name with backslashes on Windows.
    QString opened() const { return QDir::fromNativeSeparators(get("path")); }
    void load(const QString &path) const { command({"loadfile", path.toUtf8()}); }
    // Milliseconds until playback starts, or starts again after a jump, or -1. With a path, only this file counts.
    double starts(const QString &path = {}, double limit = 10) const {
        QElapsedTimer clock;
        clock.start();
        bool loaded = path.isEmpty();
        while (clock.elapsed() < limit * 1000) {
            const auto *event = next(.05);
            if (event->event_id == MPV_EVENT_FILE_LOADED && !path.isEmpty()) loaded = opened() == path;
            if (event->event_id == MPV_EVENT_PLAYBACK_RESTART && loaded) return clock.nsecsElapsed() / 1e6;
        }
        return -1;
    }
    // Why a file can't be played, or that it can.
    QString opens(const QString &path) const {
        drop();
        load(path);
        for (QElapsedTimer clock = started(); clock.elapsed() < 10000;) {
            const auto *event = next(.05);
            if (event->event_id == MPV_EVENT_PLAYBACK_RESTART) return "plays";
            if (event->event_id != MPV_EVENT_END_FILE) continue;
            const auto &end = *static_cast<mpv_event_end_file *>(event->data);
            if (end.reason == MPV_END_FILE_REASON_ERROR) return mpv_error_string(end.error);
        }
        return "nothing happens";
    }
    // Has mpv take over what it learned while it read the file, which it does before it reports a jump.
    void takeOver() const {
        drop();
        command({"seek", "0", "absolute+exact"});
        for (QElapsedTimer clock = started(); clock.elapsed() < 2000 && next(.05)->event_id != MPV_EVENT_SEEK;);
    }
    // Reads the whole file into memory, or as much as mpv wants to.
    void finishReading() const { waitUntil([this] { drop(); return get("demuxer-cache-idle") == "yes"; }, {}); }

private:
    static QElapsedTimer started() { QElapsedTimer clock; clock.start(); return clock; }
    std::unique_ptr<DriveStream> files;
    std::unique_ptr<mpv_handle, decltype(&mpv_terminate_destroy)> handle{mpv_create(), mpv_terminate_destroy};
};

// Everything about a file that Player could show or use.
QStringList describe(bool own, const QString &path) {
    const Mpv mpv(own);
    QStringList all{"opens: " + mpv.opens(path)};
    const auto add = [&](const std::initializer_list<const char *> &names, const Mpv &mpv) {
        // mpv names what a list or an edit list contains after the address it got for that. Player doesn't open what a list contains.
        for (const char *name : names) all += name + QString(": ") + mpv.get(name).remove("drive://").replace("\\\\", "/").replace('\\', '/');
    };
    add({"path", "filename", "media-title", "file-size", "file-format", "duration", "track-list", "chapter-list", "metadata", "demuxer-start-time",
         "container-fps", "seekable", "partially-seekable", "current-tracks/video/ff-index", "audio-params/channels", "cache"}, mpv);
    if (!all[0].endsWith("plays")) return all;
    mpv.command({"seek", "3", "absolute+exact"});
    mpv.starts({}, 2);
    mpv.command({"seek", "100", "absolute-percent+exact"});
    // Whether it's read to its end. mpv 0.41 doesn't always notice that it has also played it to there, no matter who reads.
    all += waitUntil([&] { mpv.drop(); return mpv.get("demuxer-cache-state").contains("\"eof\":true"); }, {}) ? "read to its end" : "not read to its end";
    // mpv only estimates how long some files are, and corrects that while it reads on, no matter who reads.
    mpv.takeOver();
    add({"duration"}, mpv);
    // Player opens a file right at its saved place. An mpv of its own has no picture left from before.
    const Mpv later(own);
    later.command({"loadfile", path.toUtf8(), "replace", "-1", "pause=yes,start=1.3"});
    later.starts(path, 2);
    // A list goes on to a file of its own, which gets neither of these and plays.
    if (later.opened() != path) return all;
    // mpv reports the start a moment before its first picture. Some raw files get none there, no matter who reads.
    if (later.get("vo-configured") == "yes") waitUntil([&] { return later.get("video-frame-info/picture-type") != "(none)"; }, {});
    add({"time-pos", "vo-configured", "video-frame-info/picture-type"}, later);
    return all;
}

// A QuickTime file with its sound inside and its picture in another file, which it names as an old Mac did.
QByteArray withPictureElsewhere(const QByteArray &movie, const QByteArray &other) {
    const auto number = [](auto value) { value = qToBigEndian(value); return QByteArray(reinterpret_cast<const char *>(&value), sizeof value); };
    const auto box = [&](const QByteArray &type, const QByteArray &body) { return number(quint32(body.size() + 8)) + type + body; };
    const QByteArray path = "/" + other;
    const auto alias = QByteArray(4, 0) + QByteArray(10, 0) + QByteArray(28, 0) + QByteArray(12, 0) + char(other.size()) + other.leftJustified(63, 0) +
        QByteArray(16, 0) + number(quint16(1)) + number(quint16(1)) + QByteArray(16, 0) + number(quint16(2)) + number(quint16(path.size())) + path +
        QByteArray(path.size() % 2, 0) + number(quint16(0xffff)) + number(quint16(0));
    bool done = false;
    const std::function<QByteArray(const QByteArray &)> change = [&](const QByteArray &boxes) {
        QByteArray changed;
        for (qsizetype at = 0, size; at + 8 <= boxes.size(); at += size) {
            size = qFromBigEndian<quint32>(boxes.constData() + at);
            if (size < 8) return QByteArray();
            const auto type = boxes.mid(at + 4, 4), body = boxes.mid(at + 8, size - 8);
            if (QByteArrayList{"moov", "trak", "mdia", "minf", "dinf"}.contains(type)) changed += box(type, change(body));
            else if (type == "dref" && !std::exchange(done, true)) changed += box(type, QByteArray(4, 0) + number(quint32(1)) + box("alis", alias));
            else changed += boxes.mid(at, size);
        }
        return changed;
    };
    return change(movie);
}

// Two Matroska files, where the chapters of the first play the other one after it.
bool makeLinked(const QString &first, const QString &second) {
    QByteArray parts[2];
    for (int i = 0; i < 2; ++i) {
        const auto &path = i ? second : first;
        if (!ffmpeg({"-f", "lavfi", "-i", "testsrc2=s=320x180:r=25:d=10", "-f", "lavfi", "-i", i ? "sine=660:d=10" : "sine=440:d=10", "-c:v", "libx264",
                     "-preset", "ultrafast", "-g", "25", "-c:a", "aac", "-f", "matroska", path})) return false;
        parts[i] = read(path);
    }
    const auto element = [](const char *id, const QByteArray &body) {
        return QByteArray::fromHex(id) + char(0x40 | body.size() >> 8) + char(body.size() & 255) + body;
    };
    const auto number = [&](const char *id, quint64 value, int size = 8) {
        value = qToBigEndian(value);
        return element(id, QByteArray(reinterpret_cast<const char *>(&value), 8).right(size));
    };
    constexpr quint64 length = 9'000'000'000;
    const auto id = QByteArray::fromHex("73A490"), clusters = QByteArray::fromHex("1F43B675");
    const auto other = parts[1].indexOf(id);
    const auto begin = parts[0].indexOf(clusters);
    if (other < 0 || begin < 0) return false;
    const auto chapter = [&](int n, const QByteArray &from) {
        return element("B6", number("73C4", quint64(n)) + number("91", 0) + number("92", length) + number("98", 0, 1) + number("4598", 1, 1) + from);
    };
    return write(first, parts[0].insert(begin, element("1043A770", element("45B9", number("45BC", 77) + number("45BD", 0, 1) + number("45DB", 1, 1) +
        number("45DD", 1, 1) + chapter(1, {}) + chapter(2, element("6E67", parts[1].mid(other + 3, 16)))))));
}

// Files that name others. All of those are called "silent …".
struct Referring { QStringList files; bool made = false; };
Referring makeReferring(const QString &folder) {
    const auto at = [&](const QString &name) { return folder + '/' + name; };
    Referring all;
    if (!ffmpeg({"-f", "lavfi", "-i", "testsrc2=s=320x180:r=25:d=12", "-f", "lavfi", "-i", "sine=440:r=48000:d=12", "-c:v", "libx264", "-preset", "ultrafast",
                 "-g", "25", "-c:a", "aac", at("silent other.mov")}) ||
        !ffmpeg({"-i", at("silent other.mov"), "-c", "copy", at("silent part.mkv")}) || !ffmpeg({"-i", at("silent other.mov"), "-c", "copy", at("silent part.ts")}) ||
        !ffmpeg({"-i", at("silent other.mov"), "-vn", at("silent sound.wav")}) || !makeLinked(at("linked.mkv"), at("silent second.mkv"))) return all;
    const QList<std::pair<QString, QByteArray>> written{
        {"picture elsewhere.mov", withPictureElsewhere(read(at("silent other.mov")), "silent other.mov")},
        {"playlist.mp4", "#EXTM3U\nsilent part.mkv\n"},
        {"stream.ts", "#EXTM3U\n#EXT-X-VERSION:3\n#EXT-X-TARGETDURATION:12\n#EXTINF:12,\nsilent part.ts\n#EXT-X-ENDLIST\n"},
        {"cue sheet.wav", "FILE \"silent sound.wav\" WAVE\n  TRACK 01 AUDIO\n    INDEX 01 00:00:00\n"},
        {"edit list.mkv", "# mpv EDL v0\nsilent part.mkv\n"}};
    for (const auto &[name, data] : written) {
        if (data.isEmpty() || !write(at(name), data)) return all;
        all.files += at(name);
    }
    all.files += at("linked.mkv");
    all.made = true;
    return all;
}

// About 3 MB a second, so FFmpeg would read an MP4 in pieces of several MB if it took it for one on the network.
bool makeLarge(const QString &path) {
    return ffmpeg({"-f", "lavfi", "-i", "testsrc2=s=1280x720:r=25:d=8,noise=alls=60:allf=t", "-f", "lavfi", "-i", "sine=440:r=48000:d=8", "-c:v", "libx264",
                   "-preset", "ultrafast", "-b:v", "24M", "-maxrate", "24M", "-bufsize", "12M", "-g", "25", "-pix_fmt", "yuv420p", "-c:a", "aac", path});
}

// Files of every kind that Player opens, some of them damaged or with a wrong ending.
QStringList makeFormats(const QString &folder) {
    const auto at = [&](const QString &name) { return folder + '/' + name; };
    const auto base = at("base.mkv");
    const QStringList sine{"-f", "lavfi", "-i", "sine=440:r=48000:d=4"};
    if (!ffmpeg(QStringList{"-f", "lavfi", "-i", "testsrc2=s=320x180:r=25:d=4"} + sine +
                QStringList{"-c:v", "libx264", "-preset", "ultrafast", "-g", "25", "-c:a", "aac", "-metadata", "title=A title", base})) return {};
    QStringList files{base};
    const auto convert = [&](const QString &name, const QStringList &input, const QStringList &options) {
        files += at(name);
        return ffmpeg(input + options + QStringList{at(name)});
    };
    for (const QString type : {"mp4", "m4v", "mov", "ts", "m2ts", "flv"})
        if (!convert(type + '.' + type, {"-i", base}, {"-c", "copy"})) return {};
    for (const QString type : {"mp3", "m4a", "aac", "flac", "wav", "aiff", "opus"})
        if (!convert(type + '.' + type, sine, {})) return {};
    if (!convert("avi.avi", {"-i", base}, {"-c:v", "mpeg4", "-c:a", "libmp3lame"}) ||
        !convert("webm.webm", {"-i", base}, {"-c:v", "libvpx", "-deadline", "realtime", "-c:a", "libopus"}) ||
        !convert("mpg.mpg", {"-i", base}, {"-c:v", "mpeg2video", "-c:a", "mp2"}) || !convert("wmv.wmv", {"-i", base}, {"-c:v", "wmv2", "-c:a", "wmav2"}) ||
        !convert("ogv.ogv", {"-i", at("webm.webm")}, {"-c", "copy", "-f", "ogg"}) || !convert("ogg.ogg", sine, {"-c:a", "flac"}) ||
        !convert("fast.mp4", {"-i", base}, {"-c", "copy", "-movflags", "+faststart"}) || !convert("raw ac3.ts", sine, {"-c:a", "ac3", "-f", "ac3"}) ||
        !convert("raw h264.mpg", {"-i", base}, {"-an", "-c", "copy", "-bsf:v", "h264_mp4toannexb", "-f", "h264"}) ||
        !convert("with cover.flac", sine, {}) || !ffmpeg({"-f", "lavfi", "-i", "color=red:s=64x64", "-frames:v", "1", at("with cover.jpg")}) ||
        !write(at("base.srt"), "1\n00:00:01,000 --> 00:00:02,000\nHello\n\n")) return {};
    const auto copy = [&](const QString &from, const QString &to, double part = 1) {
        const auto data = read(at(from));
        files += at(to);
        return write(at(to), data.left(qsizetype(double(data.size()) * part)));
    };
    if (!copy("mpg.mpg", "mpeg.mpeg") || !copy("raw ac3.ts", "raw ac3.m4a") || !copy("raw h264.mpg", "raw h264.ts") || !copy("base.mkv", "cut.mkv", .4) ||
        !copy("mp4.mp4", "cut.mp4", .4) || !copy("fast.mp4", "cut fast.mp4", .4) || !copy("base.mkv", "empty.mkv", 0) ||
        !copy("base.mkv", QString::fromUtf8("\u00fcn\u00ef \u5b57 \U0001F3AC # 50%20 100% &a=b;c.mkv")) || !copy("mp4.mp4", QString::fromUtf8("\u00fcn\u00ef \u5b57 \U0001F3AC # 50%20 100% &a=b;c.mp4")) ||
        !write(at("nonsense.mkv"), QByteArray(3000, 'x'))) return {};
#ifndef Q_OS_WIN
    // Not a name on Windows.
    if (!copy("mp3.mp3", "What? \\ http: #1.mp3")) return {};
#endif
    return files + QStringList{at("nonsense.mkv"), at("not there.mkv")};
}

int formats(const QString &folder) {
    const auto files = makeFormats(folder);
    CHECK(!files.isEmpty());
    // Linked files have a folder of their own, because mpv looks at all of its neighbours.
    const auto linked = folder + QString::fromUtf8("/Parts 100% \u00fc");
    CHECK(QDir().mkpath(linked));
    const auto referring = makeReferring(linked);
    CHECK(referring.made);
    int failed = 0;
    for (const auto &path : files + referring.files) {
        const auto today = describe(false, path), own = describe(true, path);
        if (today == own) continue;
        ++failed;
        qCritical().noquote() << "FAIL" << QFileInfo(path).fileName();
        for (qsizetype i = 0; i < qMax(today.size(), own.size()); ++i)
            if (today.value(i) != own.value(i)) qCritical().noquote() << "   mpv reads: " << today.value(i) << "\n   Player reads:" << own.value(i);
    }
    const auto parts = describe(true, linked + "/linked.mkv");
    CHECK(parts.contains("duration: 18.000000"), << parts);
    qInfo("%lld files are the same", (long long)(files.size() + referring.files.size() - failed));
    return failed;
}

// What a process has read so far.
struct Counted { qint64 reads = 0, bytes = 0; };
#ifdef Q_OS_WIN
Counted counted() {
    IO_COUNTERS now{};
    GetProcessIoCounters(GetCurrentProcess(), &now);
    return {qint64(now.ReadOperationCount), qint64(now.ReadTransferCount)};
}
#endif

// Reads files in full and notes how. On Windows it only counts, a few times, and on other systems DriveReads.c notes every read.
int notes(bool own, const QStringList &files) {
    const auto path = qEnvironmentVariable("PLAYER_READS_NOTES");
    const auto note = [&](const QString &line) {
        QFile file(path);
        if (!file.open(QFile::Append) || file.write(line.toUtf8() + '\n') < 0) qFatal("Can't write the notes");
    };
    const Mpv mpv(own, {{"demuxer-max-bytes", "400MiB"}, {"demuxer-readahead-secs", "1000"}, {"cache", "yes"}, {"cache-secs", "1000"}, {"pause", "yes"}});
#ifdef Q_OS_WIN
    const auto all = files + files + files;
#else
    const auto &all = files;
#endif
    for (const auto &file : all) {
        note("FILE " + QFileInfo(file).fileName());
#ifdef Q_OS_WIN
        const auto before = counted();
#endif
        CHECK(mpv.opens(file) == "plays", << file);
        mpv.finishReading();
#ifdef Q_OS_WIN
        const auto after = counted();
        note(QString("COUNT %1 %2").arg(after.reads - before.reads).arg(after.bytes - before.bytes));
#endif
        mpv.command({"stop"});
        CHECK(waitUntil([&] { mpv.drop(); return mpv.get("idle-active") == "yes"; }, {}));
    }
    return 0;
}

// The notes per file, once for each way.
QMap<QString, QStringList> noted(bool own, const QString &folder, const QStringList &files, const QString &watch) {
    const auto path = QFileInfo(folder).path() + "/notes.txt";
    QFile::remove(path);
    QProcess process;
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert("PLAYER_READS_NOTES", path);
    environment.insert("PLAYER_READS_FOLDER", "/Read here/");
    environment.insert("LD_PRELOAD", watch);
    environment.insert("DYLD_INSERT_LIBRARIES", watch);
    process.setProcessEnvironment(environment);
    process.setProcessChannelMode(QProcess::ForwardedChannels);
    process.start(QCoreApplication::applicationFilePath(), QStringList{"notes", own ? "new" : "today"} + files);
    QMap<QString, QStringList> all;
    if (!process.waitForFinished(120000) || process.exitCode()) return all;
    QString file;
    for (const auto &line : QString::fromUtf8(read(path)).split('\n', Qt::SkipEmptyParts)) {
        if (line.startsWith("FILE ")) file = line.mid(5);
        else all[file] += line;
    }
    return all;
}

int reads(const QString &base, const QString &watch) {
    const auto folder = base + "/Read here";
    CHECK(QDir().mkpath(folder));
    const auto at = [&](const QString &name) { return folder + '/' + name; };
    // The same pictures in every kind of file.
    CHECK(makeLarge(at("large.mp4")));
    QStringList files{at("large.mp4")};
    for (const QString name : {"large.mkv", "large.mov", "large.ts", "fast.mp4", "sound.flac", "sound.mp3"}) {
        files += at(name);
        CHECK(ffmpeg(QStringList{"-i", files[0]} + (name.startsWith("sound") ? QStringList{"-vn"} : QStringList{"-c", "copy"}) +
                     (name == "fast.mp4" ? QStringList{"-movflags", "+faststart"} : QStringList{}) + QStringList{at(name)}));
    }
    const auto today = noted(false, folder, files, watch), own = noted(true, folder, files, watch);
    CHECK(today.size() == files.size() && own.size() == files.size(), << today.size() << own.size());
    int failed = 0;
    for (const auto &path : files) {
        const auto name = QFileInfo(path).fileName();
#ifdef Q_OS_WIN
        // Other parts of the process can read something meanwhile, but hardly every time.
        const auto fewest = [](const QStringList &lines, int column) {
            double least = 1e18;
            for (const auto &line : lines) least = qMin(least, line.split(' ').value(column).toDouble());
            return least;
        };
        const double reads[]{fewest(today[name], 1), fewest(own[name], 1)}, bytes[]{fewest(today[name], 2), fewest(own[name], 2)};
        const bool same = std::abs(reads[1] - reads[0]) <= 3 + reads[0] * .1 && std::abs(bytes[1] - bytes[0]) <= 20000 + bytes[0] * .02;
        qInfo("%.0f and %.0f reads, %.0f and %.0f bytes", reads[0], reads[1], bytes[0], bytes[1]);
#else
        const auto places = [](const QStringList &lines) { return lines.filter(QRegularExpression("^READ ")); };
        const bool same = !places(today[name]).isEmpty() && places(today[name]) == places(own[name]);
#endif
        qInfo().noquote() << (same ? "same reads" : "OTHER READS") << name << today[name].size() << own[name].size();
        failed += !same;
        if (!same) qCritical().noquote() << "   mpv:   " << today[name].mid(0, 12).join("; ") << "\n   Player:" << own[name].mid(0, 12).join("; ");
    }
#ifndef Q_OS_WIN
    // Nothing else opens a file, not even one that another file names.
    const auto referring = makeReferring(folder);
    CHECK(referring.made);
    const auto opened = noted(true, folder, referring.files, watch);
    CHECK(opened.size() == referring.files.size());
    const auto self = QFileInfo(QCoreApplication::applicationFilePath()).fileName();
    for (auto file = opened.begin(); file != opened.end(); ++file) {
        const auto opens = file->filter(QRegularExpression("^OPEN "));
        CHECK(!opens.isEmpty(), << file.key());
        for (const auto &line : opens) CHECK(line.startsWith("OPEN " + self + '\t'), << file.key() << line);
        const bool others = std::any_of(opens.begin(), opens.end(), [](const QString &line) { return line.contains("\tsilent "); });
        // FFmpeg could open this one's other file by itself. mpv has that switched off.
        CHECK(others == (file.key() != "picture elsewhere.mov"), << file.key() << opens);
    }
    qInfo("Only Player opens the files that others name");
#endif
    return failed;
}

// Files called "silent …" are on a drive that doesn't answer, as long as this says so.
class SilentDrive {
public:
    SilentDrive() {
        DriveStream::asking = [](const std::string &path) {
            if (path.find("/silent ") == std::string::npos) return;
            std::unique_lock locked(lock);
            ++held;
            changed.wait(locked, [] { return answers; });
            --held;
        };
    }
    ~SilentDrive() {
        set(true);
        waitUntil([] { return !DriveStream::leftBehind(); }, {});
    }
    void set(bool now) {
        const std::lock_guard locked(lock);
        answers = now;
        changed.notify_all();
    }
    int waiting() {
        const std::lock_guard locked(lock);
        return held;
    }
private:
    static inline std::mutex lock;
    static inline std::condition_variable changed;
    static inline bool answers = true;
    static inline int held = 0;
};

int stuck(const QString &folder) {
    // Far less than any drive's silence, and far more than a switch needs on a slow computer.
    constexpr double prompt = 3000;
    const auto good = folder + "/good.mkv", silent = folder + "/silent film.mkv", movie = folder + "/silent film.mp4";
    CHECK(ffmpeg({"-f", "lavfi", "-i", "testsrc2=s=320x180:r=25:d=60", "-f", "lavfi", "-i", "sine=440:r=48000:d=60", "-c:v", "libx264", "-preset", "ultrafast",
                  "-g", "25", "-c:a", "aac", silent}) && ffmpeg({"-i", silent, "-c", "copy", movie}) && QFile::copy(silent, good));
    const auto referring = makeReferring(folder);
    CHECK(referring.made);
    SilentDrive drive;
    // After a failed check too, the drive answers again before mpv ends.
    const auto again = [&] { drive.set(true); };
    double slowest = 0;
    const auto answersAgain = [&] {
        drive.set(true);
        return waitUntil([] { return !DriveStream::leftBehind(); }, {});
    };
    {
        const Mpv mpv(true);
        const auto failed = qScopeGuard(again);
        for (const QString when : {"opening", "playing", "jumping"}) for (const auto &file : {silent, movie}) {
            mpv.drop();
            if (when == "opening") drive.set(false);
            mpv.load(file);
            if (when != "opening") {
                CHECK(mpv.starts(file) >= 0, << when);
                drive.set(false);
                if (when == "jumping") mpv.command({"seek", "40", "absolute+exact"});
            }
            CHECK(waitUntil([&] { mpv.drop(); return drive.waiting() > 0; }, {}), << when);
            mpv.load(good);
            const double took = mpv.starts(good, 20);
            CHECK(took >= 0 && took < prompt, << when << took);
            CHECK(drive.waiting() > 0 && DriveStream::leftBehind() > 0, << when);
            slowest = qMax(slowest, took);
            CHECK(answersAgain());
        }
        // The same with a file that names another one on that drive.
        for (const auto &file : referring.files) {
            const bool alone = file.endsWith("picture elsewhere.mov");
            mpv.drop();
            drive.set(false);
            mpv.load(file);
            CHECK(alone ? mpv.starts(file) >= 0 : waitUntil([&] { mpv.drop(); return drive.waiting() > 0; }, {}), << file);
            CHECK(!alone || !drive.waiting());
            mpv.load(good);
            const double took = mpv.starts(good, 20);
            CHECK(took >= 0 && took < prompt, << file << took);
            slowest = qMax(slowest, took);
            CHECK(answersAgain());
        }
        // Nobody waits longer and longer for a drive that stays silent, and the threads don't pile up.
        drive.set(false);
        for (int i = 0; i < DriveStream::mostLeftBehind + 6; ++i) {
            mpv.drop();
            mpv.load(silent);
            const bool full = DriveStream::leftBehind() == DriveStream::mostLeftBehind;
            // Then mpv reads it itself, and here that works.
            CHECK(full ? mpv.starts(silent) >= 0 : waitUntil([&, before = DriveStream::leftBehind()] { mpv.drop(); return drive.waiting() > before; }, {}), << i);
            mpv.load(good);
            const double took = mpv.starts(good, 20);
            CHECK(took >= 0 && took < prompt, << i << took);
            CHECK(DriveStream::leftBehind() == qMin(i + 1, DriveStream::mostLeftBehind), << i << DriveStream::leftBehind());
        }
        CHECK(answersAgain());
    }
    // mpv ends too.
    QElapsedTimer clock;
    {
        const Mpv mpv(true);
        drive.set(false);
        mpv.load(silent);
        CHECK(waitUntil([&] { mpv.drop(); return drive.waiting() > 0; }, {}));
        clock.start();
    }
    CHECK(clock.elapsed() < prompt, << clock.elapsed());
    CHECK(answersAgain());
    qInfo("The slowest of the switches took %.0f ms", slowest);
    return 0;
}

int files(const QString &folder) {
    const auto whole = folder + "/whole.ts", film = folder + "/film.mkv";
    CHECK(ffmpeg({"-f", "lavfi", "-i", "testsrc2=s=640x360:r=25:d=20", "-f", "lavfi", "-i", "sine=440:r=48000:d=20", "-c:v", "libx264", "-preset", "ultrafast",
                  "-g", "25", "-b:v", "4M", "-c:a", "aac", whole}) && ffmpeg({"-i", whole, "-c", "copy", film}));
    const auto data = read(whole);
    for (const bool own : {false, true}) {
        const auto place = folder + (own ? "/new" : "/today");
        CHECK(QDir().mkpath(place));
        const Mpv mpv(own);
        // A download that goes on while it plays. mpv is faster, and waits at the end for more.
        const auto growing = place + "/growing.ts";
        const auto begin = data.size() / 2, step = data.size() / 20;
        CHECK(write(growing, data.left(begin)));
        mpv.set("pause", "yes");
        CHECK(mpv.opens(growing) == "plays");
        std::thread download([&] {
            QFile file(growing);
            if (!file.open(QFile::Append | QFile::Unbuffered)) return;
            for (auto at = begin; at < data.size(); at += step) {
                file.write(data.mid(at, step));
                QThread::msleep(300);
            }
        });
        QThread::msleep(100);
        mpv.set("speed", "20");
        mpv.set("pause", "no");
        const auto goesOn = [&] { return mpv.get("time-pos").toDouble() > 15; };
        CHECK(waitUntil([&] { mpv.drop(); return goesOn() || mpv.get("eof-reached") == "yes"; }, {}));
        const auto end = mpv.get("time-pos");
        download.join();
        CHECK(goesOn(), << own << end);
        mpv.set("speed", "1");
        // Renamed and deleted while it's open, as other programs do.
        const auto name = place + "/film.mkv", renamed = place + "/renamed.mkv";
        CHECK(QFile::copy(film, name));
        CHECK(mpv.opens(name) == "plays");
        CHECK(QFile::rename(name, renamed), << own);
        mpv.drop();
        mpv.command({"seek", "10", "absolute+exact"});
        CHECK(mpv.starts() >= 0, << own);
        CHECK(QFile::remove(renamed), << own);
        mpv.drop();
        mpv.command({"seek", "16", "absolute+exact"});
        CHECK(mpv.starts() >= 0, << own);
        // The file is closed once mpv says so. Windows only then lets go of the folder.
        CHECK(QFile::remove(growing));
        mpv.drop();
        mpv.command({"stop"});
        CHECK(waitUntil([&] { return mpv.next(.01)->event_id == MPV_EVENT_END_FILE; }, {}));
        CHECK(QDir().rmdir(place), << own);
        // As long a path as the system takes, with unusual characters.
        auto deep = folder + (own ? "/n" : "/t");
        const auto part = QString::fromUtf8("/\u00fcn\u00ef \u5b57 \U0001F3AC 100%");
#ifdef Q_OS_WIN
        constexpr int longest = 259;
        const auto length = [](const QString &path) { return path.size(); };
#else
        constexpr int longest = 1000;
        const auto length = [](const QString &path) { return QFile::encodeName(path).size(); };
#endif
        while (length(deep + part + "/f.mp4") <= longest) deep += part;
        CHECK(QDir().mkpath(deep) && ffmpeg({"-i", film, "-c", "copy", folder + "/short.mp4"}) && QFile::copy(folder + "/short.mp4", deep + "/f.mp4"));
        CHECK(mpv.opens(deep + "/f.mp4") == "plays", << own << deep.size());
        CHECK(mpv.opened() == deep + "/f.mp4");
    }
    qputenv("PLAYER_QT_MPV_READS_FILES", "1");
    std::unique_ptr<mpv_handle, decltype(&mpv_terminate_destroy)> plain(mpv_create(), mpv_terminate_destroy);
    CHECK(mpv_initialize(plain.get()) >= 0 && !DriveStream::attach(plain.get()));
    qunsetenv("PLAYER_QT_MPV_READS_FILES");
    return 0;
}

int speed(const QStringList &files) {
    const Mpv both[]{Mpv(false, {{"hwdec", "auto-safe"}, {"pause", "yes"}}), Mpv(true, {{"hwdec", "auto-safe"}, {"pause", "yes"}})};
    int turn = 0;
    const auto compare = [&](const QString &what, int count, const std::function<double(const Mpv &, int)> &step) {
        QList<double> before, after, differences;
        for (int i = 0; i < count; ++i) {
            double took[2];
            const int first = turn++ % 2;
            for (const int way : {first, 1 - first}) {
                // Neither still reads for the step before.
                for (const auto &mpv : both) mpv.finishReading();
                took[way] = step(both[way], i);
                if (took[way] < 0) qFatal("Nothing plays after 10 seconds");
            }
            before += took[0];
            after += took[1];
            differences += took[1] - took[0];
        }
        const auto middle = [](QList<double> values) { std::sort(values.begin(), values.end()); return values[values.size() / 2]; };
        // Where the middle of the differences lies with 95% certainty.
        QList<double> middles;
        QRandomGenerator random(1);
        for (int i = 0; i < 2000; ++i) {
            QList<double> some;
            for (int n = 0; n < count; ++n) some += differences[random.bounded(count)];
            middles += middle(some);
        }
        std::sort(middles.begin(), middles.end());
        qInfo().noquote() << QString("%1 mpv %2 ms, Player %3 ms, difference %4 (%5 to %6), %7 pairs").arg(what, -28).arg(middle(before), 0, 'f', 0)
            .arg(middle(after), 0, 'f', 0).arg(middle(differences), 0, 'f', 1).arg(middles[50], 0, 'f', 1).arg(middles[1949], 0, 'f', 1).arg(count);
    };
    for (const auto &path : files) {
        const auto name = QFileInfo(path).fileName();
        for (const auto &mpv : both) CHECK(mpv.opens(path) == "plays", << path);
        compare(name + " opening", 15, [&](const Mpv &mpv, int) { mpv.drop(); mpv.load(path); return mpv.starts(path); });
        const double length = both[0].get("duration").toDouble();
        compare(name + " jumping", 25, [&](const Mpv &mpv, int i) {
            mpv.drop();
            mpv.command({"seek", QByteArray::number(std::fmod((i + 1) * .381966, 1) * (length - 2)), "absolute+exact"});
            return mpv.starts();
        });
    }
    return 0;
}

// In MiB.
double memory() {
#ifdef Q_OS_WIN
    PROCESS_MEMORY_COUNTERS counters{};
    GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof counters);
    return double(counters.PagefileUsage) / (1 << 20);
#elif defined(Q_OS_MACOS)
    task_vm_info_data_t info{};
    mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
    task_info(mach_task_self(), TASK_VM_INFO, reinterpret_cast<task_info_t>(&info), &count);
    return double(info.phys_footprint) / (1 << 20);
#else
    return read("/proc/self/statm").split(' ').value(1).toDouble() * double(sysconf(_SC_PAGESIZE)) / (1 << 20);
#endif
}

int soak(const QString &folder, const QString &way, double minutes, quint32 seed) {
    const auto formats = makeFormats(folder);
    CHECK(!formats.isEmpty() && makeLarge(folder + "/large.mp4") && ffmpeg({"-i", folder + "/large.mp4", "-c", "copy", folder + "/large.mkv"}));
    const Mpv mpv(way != "today");
    QStringList files{folder + "/large.mp4", folder + "/large.mkv"};
    for (const auto &path : formats) if (mpv.opens(path) == "plays") files += path;
    CHECK(files.size() > 30, << files.size());
    // The drive stops now and then.
    if (way == "shaky") DriveStream::asking = [](const std::string &) {
        if (QRandomGenerator::global()->bounded(300) == 0) QThread::msleep(QRandomGenerator::global()->bounded(2500));
    };
    QRandomGenerator random(seed);
    QElapsedTimer clock;
    clock.start();
    int opened = 0, jumps = 0, minute = 0;
    double early = 0, now = 0;
    while (clock.elapsed() < minutes * 60000) {
        const auto &path = files[random.bounded(files.size())];
        mpv.drop();
        mpv.load(path);
        // Now and then the next file comes before this one has opened.
        if (random.bounded(5) == 0) { QThread::msleep(random.bounded(40)); continue; }
        CHECK(mpv.starts(path) >= 0, << "after" << opened << "files and" << clock.elapsed() / 1000 << "s" << path);
        ++opened;
        for (int step = random.bounded(5); step > 0; --step) {
            const int kind = random.bounded(4);
            if (kind == 0) mpv.command({"cycle", "pause"});
            else if (kind == 1) QThread::msleep(random.bounded(400));
            else mpv.command({"seek", QByteArray::number(random.bounded(95)), kind == 2 ? "absolute-percent+exact" : "absolute-percent"}), ++jumps;
            QThread::msleep(random.bounded(60));
        }
        if (clock.elapsed() / 60000 < minute) continue;
        ++minute;
        now = memory();
        // mpv and its libraries have made most of what they keep by then.
        if (minute <= 5) early = qMax(early, now);
        qInfo("%2d min: %d files opened, %d jumps, %.0f MiB, %d threads left behind", minute - 1, opened, jumps, now, DriveStream::leftBehind());
    }
    mpv.command({"stop"});
    CHECK(waitUntil([&] { mpv.drop(); return !DriveStream::leftBehind(); }, {}));
    CHECK(minutes < 10 || now < early * 1.15 + 20, << early << now);
    return 0;
}
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    // mpv wants its numbers with a point.
    setlocale(LC_NUMERIC, "C");
    const auto arguments = app.arguments();
    const auto what = arguments.value(1), way = arguments.value(2);
    if (what == "notes") return notes(way == "new", arguments.mid(3));
    // mpv makes paths absolute, and its files are recognized by them.
    const auto paths = [&](int from) {
        QStringList all;
        for (const auto &path : arguments.mid(from)) all += QFileInfo(path).absoluteFilePath();
        return all;
    };
    if (what == "speed") return speed(paths(2));
    if (what == "tell") {
        for (const auto &path : paths(3)) qInfo().noquote() << describe(way == "new", path).join('\n');
        return 0;
    }
    QTemporaryDir made;
    CHECK(made.isValid());
    const auto folder = QFileInfo(made.path()).canonicalFilePath();
    if (what == "formats") return formats(folder);
    if (what == "reads") return reads(folder, way);
    if (what == "stuck") return stuck(folder);
    if (what == "files") return files(folder);
    if (what == "soak") return soak(folder, way, arguments.value(3).toDouble(), arguments.value(4).toUInt());
    qCritical("Say what to do: formats, reads, stuck, files, tell, speed or soak");
    return 2;
}
