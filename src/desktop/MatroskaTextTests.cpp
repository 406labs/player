#include "MatroskaText.h"
#include "PlaybackStore.h"
#include <QBuffer>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QProcess>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include <cmath>

#define CHECK(test) do { if (!(test)) { qCritical("Failure at %d: %s", __LINE__, #test); return 1; } } while (0)

namespace {
QByteArray number(quint64 value, int length) {
    QByteArray bytes;
    for (int i = length - 1; i >= 0; --i) bytes += char(value >> 8 * i);
    return bytes;
}
QByteArray number(quint64 value) {
    int length = 1;
    while (length < 8 && value >> 8 * length) ++length;
    return number(value, length);
}
QByteArray name(quint32 id) { return number(id); }
QByteArray element(quint32 id, const QByteArray &data) { return name(id) + number((quint64(1) << 56) | quint64(data.size()), 8) + data; }
QByteArray element(quint32 id, quint64 value) { return element(id, number(value)); }
QByteArray shortSize(quint32 id, const QByteArray &data) { return name(id) + number((quint64(1) << 28) | quint64(data.size()), 4) + data; }
QByteArray unknownSize(quint32 id, const QByteArray &data) { return name(id) + "\x01\xFF\xFF\xFF\xFF\xFF\xFF\xFF" + data; }

struct Line {
    int track;
    int time;
    QByteArray text;
    int duration = 2000;
};
struct Film {
    // Each is a type, a codec and more fields.
    struct Track { int type; QByteArray codec, extra = {}; };
    QList<Track> tracks{{1, "V_TEST"}, {2, "A_TEST"}, {17, "S_TEXT/UTF8"}, {17, "S_HDMV/PGS"}, {17, "S_TEXT/ASS", element(0x536E, "Signs") + element(0x22B59C, "spa")}};
    QList<Line> lines{{3, 1000, "One"}, {3, 9000, "Two"}, {5, 2000, "0,0,Main,,0,0,0,,{\\an8}Uno, dos"}};
    int firstPicture = 0, padding = 0, lacing = 0, wrongTrack = 0;
    bool index = true, relative = true, unknown = false, simple = false, indexFirst = false, mixedHeads = false;
    quint64 scale = 1000000;

    // A cluster every 5 seconds, each with some picture before the text.
    QByteArray write() const {
        const auto head = element(0x1A45DFA3, element(0x4282, "matroska"));
        QByteArray entries;
        for (int i = 0; i < tracks.size(); ++i)
            entries += element(0xAE, element(0xD7, quint64(i + 1)) + element(0x83, quint64(tracks[i].type)) + element(0x86, tracks[i].codec) + tracks[i].extra);
        const auto info = element(0x1549A966, element(0x2AD7B1, scale)), list = element(0x1654AE6B, entries);
        const auto build = [&](qint64 indexAt, qint64 clustersAt, QByteArray &cues, QByteArray &clusters) {
            cues.clear();
            clusters.clear();
            for (int from = 0; from < 15000; from += 5000) {
                QByteArray body = element(0xE7, quint64(from)) + element(0xA3, QByteArray("\x81\x00\x00\x80", 4) + QByteArray(100 + padding, 'v'));
                cues += element(0xBB, element(0xB3, quint64(from + firstPicture)) + element(0xB7, element(0xF7, 1) + element(0xF1, quint64(clustersAt + clusters.size()))));
                for (const auto &line : lines) {
                    if (line.time < from || line.time >= from + 5000) continue;
                    auto position = element(0xF7, quint64(line.track)) + element(0xF1, quint64(clustersAt + clusters.size()));
                    if (relative) position += element(0xF0, quint64(body.size()));
                    cues += element(0xBB, element(0xB3, quint64(line.time)) + element(0xB7, position));
                    const auto block = number(0x80 | quint64(wrongTrack ? wrongTrack : line.track)) + number(quint64(line.time - from), 2) + char(lacing) + line.text;
                    body += simple ? element(0xA3, block) : element(0xA0, element(0xA1, block) + element(0x9B, quint64(line.duration)));
                }
                clusters += unknown ? unknownSize(0x1F43B675, body) : mixedHeads && from ? shortSize(0x1F43B675, body) : element(0x1F43B675, body);
            }
            return indexAt;
        };
        QByteArray cues, clusters;
        const auto seek = [&](qint64 at) {
            return element(0x114D9B74, element(0x4DBB, element(0x53AB, number(0x1C53BB6B)) + element(0x53AC, number(quint64(at), 8))));
        };
        const auto front = seek(0).size() + info.size() + list.size();
        build(0, front, cues, clusters);
        const auto indexed = element(0x1C53BB6B, cues);
        // The places depend on how large the index is only when it comes first.
        if (indexFirst) build(front, front + indexed.size(), cues, clusters);
        const auto at = indexFirst ? front : front + clusters.size();
        const auto last = index ? element(0x1C53BB6B, cues) : QByteArray();
        const auto body = seek(at) + info + list + (indexFirst ? last + clusters : clusters + last);
        return head + (unknown ? unknownSize(0x18538067, body) : element(0x18538067, body));
    }
};

std::optional<QList<MatroskaText::Track>> read(QByteArray bytes) {
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::ReadOnly);
    return MatroskaText::read(buffer);
}
bool near(double a, double b) { return std::abs(a - b) < .002; }

// Counts what is read of a file.
class Counted : public QIODevice {
public:
    explicit Counted(const QByteArray &data) : data(data) { open(QIODevice::ReadOnly | QIODevice::Unbuffered); }
    qint64 size() const override { return data.size(); }
    bool seek(qint64 to) override { return QIODevice::seek(to); }
    qint64 total = 0;
    int reads = 0;
protected:
    qint64 readData(char *to, qint64 most) override {
        const auto part = data.mid(pos(), most);
        memcpy(to, part.constData(), size_t(part.size()));
        total += part.size();
        ++reads;
        return part.size();
    }
    qint64 writeData(const char *, qint64) override { return -1; }
private:
    const QByteArray data;
};
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    // Every text track, with FFmpeg's numbers and names.
    for (const auto &[unknown, simple, indexFirst] : {std::tuple{false, false, false}, {true, false, false}, {false, true, false}, {true, false, true}}) {
        Film film;
        film.unknown = unknown;
        film.simple = simple;
        film.indexFirst = indexFirst;
        const auto found = read(film.write());
        CHECK(found && found->size() == 2);
        const auto &first = found->first(), &second = found->last();
        CHECK(first.stream == 2 && first.codec == "subrip" && first.language == "eng" && first.title.isEmpty() && first.cues.size() == 2);
        CHECK(near(first.cues[0].start, 1) && near(first.cues[0].end, simple ? 5 : 3) && first.cues[0].text == "One");
        CHECK(near(first.cues[1].start, 9) && first.cues[1].text == "Two");
        CHECK(second.stream == 4 && second.codec == "ass" && second.language == "spa" && second.title == "Signs");
        CHECK(second.cues.size() == 1 && second.cues[0].text == "0,0,Main,,0,0,0,,{\\an8}Uno, dos");
    }
    {
        // FFmpeg gives a kind of track it doesn't know no number.
        Film film;
        film.tracks.insert(1, {18, "B_TEST"});
        for (auto &line : film.lines) ++line.track;
        const auto found = read(film.write());
        CHECK(found && found->first().stream == 2 && found->last().stream == 4);
    }
    {
        // Playback counts from the first picture, and the file can count in other units than milliseconds.
        Film film;
        film.firstPicture = 500;
        film.scale = 2000000;
        const auto found = read(film.write());
        CHECK(found && near(found->first().cues[0].start, 1) && near(found->first().cues[0].end, 5));
    }
    {
        // Packed text, and text that lacks what all lines have in common.
        const auto encoding = [](const QByteArray &fields) { return element(0x6D80, element(0x6240, element(0x5034, fields))); };
        Film film;
        film.tracks[2].extra = encoding(element(0x4254, quint64(0)));
        film.tracks[4].extra = encoding(element(0x4254, 3) + element(0x4255, "0,0,"));
        for (auto &line : film.lines) line.text = line.track == 3 ? qCompress(line.text).mid(4) : line.text.mid(4);
        auto found = read(film.write());
        CHECK(found && found->first().cues[1].text == "Two" && found->last().cues[0].text.startsWith("0,0,Main,"));
        // A little that unpacks to very much, again and again.
        film.lines[0].text = qCompress(QByteArray(20'000'000, 'x')).mid(4);
        while (film.lines.size() < 3000) film.lines.prepend(film.lines[0]);
        QElapsedTimer clock;
        clock.start();
        CHECK(!read(film.write()) && clock.elapsed() < 5000);
        // Packed in a way Player doesn't know.
        film = {};
        film.tracks[2].extra = encoding(element(0x4254, 2));
        CHECK(!read(film.write()));
        film.tracks[2].extra = element(0x6D80, element(0x6240, element(0x5033, 1)));
        CHECK(!read(film.write()));
    }
    {
        // Without a way to every line, FFmpeg has to read the file.
        Film film;
        film.index = false;
        CHECK(!read(film.write()));
        film = {};
        film.relative = false;
        CHECK(!read(film.write()));
        film = {};
        film.lines.removeLast();
        CHECK(!read(film.write()));
        film = {};
        film.wrongTrack = 5;
        CHECK(!read(film.write()));
        film = {};
        film.lacing = 2;
        CHECK(!read(film.write()));
        film = {};
        film.tracks[2].codec = "S_TEXT/NEW";
        CHECK(!read(film.write()));
        const auto whole = Film().write();
        CHECK(!read(whole.first(whole.size() - 200)) && !read({}) && !read("not a video") && !read(whole.first(20)));
        // Nothing to look for needs no index.
        film = {};
        film.tracks = {{1, "V_TEST"}, {17, "S_HDMV/PGS"}};
        film.lines.clear();
        film.index = false;
        const auto none = read(film.write());
        CHECK(none && none->isEmpty());
        // It can be stopped.
        auto bytes = whole;
        QBuffer buffer(&bytes);
        buffer.open(QIODevice::ReadOnly);
        int asked = 0;
        CHECK(!MatroskaText::read(buffer, [&](double) { return ++asked > 8; }) && asked < 12);
    }
    {
        // Only a small part of a file is read, and all of it if that is quicker.
        Film film;
        film.padding = 10'000'000;
        Counted large(film.write());
        CHECK(MatroskaText::read(large) && large.total < large.size() / 1000);
        film.padding = 90'000;
        film.lines = {{5, 0, "0,0,,,,,,,x"}};
        for (int time = 0; time < 15000; time += 5000) film.lines.append({3, time, "Line"});
        CHECK(read(film.write()));
    }
    {
        // Each jump takes a hard disk some time, so there's one for a line. The head of its cluster is only read if it isn't like the last one.
        Film film;
        for (int time = 5000; time < 9000; time += 100) film.lines.append({3, time, "Line"});
        Counted alike(film.write());
        film.mixedHeads = true;
        Counted mixed(film.write());
        const auto one = MatroskaText::read(alike), other = MatroskaText::read(mixed);
        CHECK(one && other && one->first().cues.size() == 42 && other->first().cues.size() == 42 && other->first().cues.last().text == "Two");
        CHECK(alike.reads < 60 && mixed.reads > alike.reads && mixed.reads <= alike.reads + 3);
    }
    QTemporaryDir dir;
    {
        // What FFmpeg writes, and the text FFmpeg finds in it.
        const auto srt = dir.filePath("in.srt"), video = dir.filePath("video.mkv");
        QFile file(srt);
        CHECK(file.open(QIODevice::WriteOnly) && file.write("1\n00:00:00,500 --> 00:00:01,250\nFirst\n\n2\n00:00:02,000 --> 00:00:03,000\nSecond, two\nrows\n\n") > 0);
        file.close();
        const auto ffmpeg = [](const QStringList &args) {
            QProcess process;
            process.start("ffmpeg", QStringList{"-nostdin", "-v", "error", "-y"} + args);
            return process.waitForFinished(60000) && !process.exitCode() ? process.readAllStandardOutput() : QByteArray("failed");
        };
        CHECK(ffmpeg({"-f", "lavfi", "-i", "color=red:size=64x36:rate=10:duration=4", "-i", srt, "-map", "0:v", "-map", "1", "-map", "1",
                      "-c:v", "mpeg4", "-c:s:0", "srt", "-c:s:1", "ass", video}).isEmpty());
        QFile made(video);
        CHECK(made.open(QIODevice::ReadOnly));
        const auto found = MatroskaText::read(made);
        CHECK(found && found->size() == 2 && found->first().stream == 1 && found->last().stream == 2);
        const auto expected = SubtitleTiming::parseSrt(ffmpeg({"-i", video, "-map", "0:1", "-f", "srt", "pipe:1"}));
        CHECK(expected.size() == 2 && found->first().cues.size() == 2 && found->last().cues.size() == 2);
        for (int i = 0; i < 2; ++i) {
            const auto &cue = found->first().cues[i];
            CHECK(near(cue.start, expected[i].start) && near(cue.end, expected[i].end) && QString::fromUtf8(cue.text).trimmed() == expected[i].text);
        }
    }
    {
        // Damaged and made-up files give wrong text or none, but never harm. More rounds are for a build with an address checker.
        const int rounds = std::max(1, qEnvironmentVariableIntValue("PLAYER_TEST_ROUNDS")) * 4000;
        Film packed;
        packed.tracks[2].extra = element(0x6D80, element(0x6240, element(0x5034, element(0x4254, quint64(0)))));
        for (auto &line : packed.lines) if (line.track == 3) line.text = qCompress(line.text).mid(4);
        Film open;
        open.unknown = open.indexFirst = true;
        Film mixed;
        mixed.mixedHeads = true;
        const QList<QByteArray> originals{Film().write(), packed.write(), open.write(), mixed.write()};
        QRandomGenerator random(180);
        QElapsedTimer clock;
        clock.start();
        int survived = 0;
        qint64 slowest = 0;
        for (int round = 0; round < rounds; ++round) {
            auto bytes = originals.at(round % originals.size());
            for (int change = random.bounded(1, 6); change; --change) {
                const auto at = random.bounded(bytes.size());
                switch (random.bounded(6)) {
                case 0: bytes[at] = char(random.bounded(256)); break;
                case 1: bytes[at] = char(bytes.at(at) ^ (1 << random.bounded(8))); break;
                // Sizes that say too much.
                case 2: for (auto i = at; i < std::min<qsizetype>(at + 8, bytes.size()); ++i) bytes[i] = char(0xFF); break;
                case 3: bytes.remove(at, random.bounded(1, 30)); break;
                case 4: bytes.insert(at, bytes.mid(random.bounded(bytes.size()), random.bounded(1, 200))); break;
                case 5: if (random.bounded(4) == 0) bytes.truncate(at + 1); break;
                }
                if (bytes.isEmpty()) bytes = "x";
            }
            const auto before = clock.elapsed();
            if (const auto found = read(bytes)) {
                ++survived;
                for (const auto &track : *found)
                    for (const auto &cue : track.cues) CHECK(cue.start >= 0 && cue.end >= cue.start && cue.end < 1e6 && cue.text.size() <= 128 * 1024);
            }
            slowest = std::max(slowest, clock.elapsed() - before);
        }
        CHECK(survived > rounds / 100 && survived < rounds && slowest < 2000);
        qInfo("%d damaged files: %d still gave text, the slowest took %lld ms", rounds, survived, slowest);
    }
    return 0;
}
