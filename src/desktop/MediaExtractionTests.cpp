#include "MediaExtraction.h"
#include <QDebug>
#include <QBuffer>
#include <QTemporaryDir>
#include <QtEndian>
#include <algorithm>
#include <cmath>
#include <tuple>

#define CHECK(test) do { if (!(test)) { qCritical("Failure at %d: %s", __LINE__, #test); return 1; } } while (0)

namespace {
constexpr int rate = 8000;

QByteArray run(const QString &program, const QStringList &args) {
    QProcess process;
    process.setProcessChannelMode(QProcess::ForwardedErrorChannel);
    process.start(program, args);
    if (!process.waitForFinished(60000) || process.exitStatus() != QProcess::NormalExit || process.exitCode()) return {};
    return process.readAllStandardOutput();
}

bool ffmpeg(const QStringList &args) {
    QProcess process;
    process.setProcessChannelMode(QProcess::ForwardedChannels);
    process.start("ffmpeg", QStringList{"-nostdin", "-v", "error", "-y"} + args);
    return process.waitForFinished(60000) && process.exitStatus() == QProcess::NormalExit && !process.exitCode();
}

// 0.3 s tones at 1, 3, 5… seconds, starting from the given time.
QString tones(double from, double length) {
    return QString("aevalsrc=0.5*sin(2*PI*700*t)*between(mod(t+%1\\,2)\\,1\\,1.3):s=48000:d=%2").arg(from).arg(length);
}

struct Timeline {
    QList<double> sounds;
    double length = 0;
};

Timeline read(const QString &file, std::optional<double> origin, double from = 0, double length = 0, const QString &filters = {}) {
    const auto pcm = run("ffmpeg", QStringList{"-nostdin", "-v", "error", "-protocol_whitelist", "file,pipe"} +
        MediaExtraction::timedAudio({"-i", file, "-map", "0:a:0"}, origin, rate, from, length, filters) + QStringList{"pipe:1"});
    Timeline result;
    result.length = double(pcm.size()) / 2 / rate;
    int quiet = 10;
    for (qsizetype i = 0; i + 160 <= pcm.size(); i += 160) { // 10 ms
        int peak = 0;
        for (int j = 0; j < 160; j += 2) peak = qMax(peak, std::abs(int(qFromLittleEndian<qint16>(pcm.constData() + i + j))));
        if (peak < 2500) { ++quiet; continue; }
        if (quiet >= 10) result.sounds.append(from + i / 2. / rate);
        quiet = 0;
    }
    return result;
}

QList<double> samples(const QString &file, const QString &filters = {}, int channels = 1, double from = 0, double length = 0, double back = 0) {
    const auto pcm = run("ffmpeg", QStringList{"-nostdin", "-v", "error"} +
        MediaExtraction::timedAudio({"-i", file, "-map", "0:a:0"}, 0, rate, from, length, filters, channels, back) + QStringList{"pipe:1"});
    QList<double> result;
    for (qsizetype i = 0; i + 2 <= pcm.size(); i += 2) result.append(qFromLittleEndian<qint16>(pcm.constData() + i) / 32768.);
    return result;
}

bool heard(const Timeline &timeline, const QList<double> &times) {
    bool same = timeline.sounds.size() == times.size();
    for (qsizetype i = 0; same && i < times.size(); ++i) same = std::abs(timeline.sounds.at(i) - times.at(i)) < .06;
    if (!same) qCritical() << "Heard" << timeline.sounds << "instead of" << times;
    return same;
}

double start(const QString &file) {
    return run("ffprobe", {"-v", "error", "-show_entries", "format=start_time", "-of", "csv=p=0", file}).trimmed().toDouble();
}

// A recording that switches between stereo and 5.1, as broadcasts do. TS files can be joined.
bool record(const QString &file, const QList<QPair<int, double>> &parts) {
    QFile whole(file);
    if (!whole.open(QFile::WriteOnly)) return false;
    double at = 0;
    for (const auto &[channels, length] : parts) {
        const auto part = file + ".part.ts";
        if (!ffmpeg({"-f", "lavfi", "-i", tones(at, length), "-af", channels == 6 ? "pan=5.1|FC=c0|FL=0.3*c0|FR=0.3*c0" : "pan=stereo|FL=c0|FR=c0",
                     "-c:a", "ac3", "-output_ts_offset", QString::number(at), part})) return false;
        QFile input(part);
        if (!input.open(QFile::ReadOnly) || whole.write(input.readAll()) <= 0) return false;
        at += length;
    }
    return true;
}
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir dir;
    CHECK(dir.isValid());
    const QList<double> all{1, 3, 5, 7, 9, 11};

    const auto steady = dir.filePath("steady.ts"), once = dir.filePath("once.ts"), often = dir.filePath("often.ts");
    CHECK(record(steady, {{2, 4}, {2, 8}}) && record(once, {{2, 4}, {6, 8}}) && record(often, {{6, 3.5}, {2, 2}, {6, 2}, {2, 4.5}}));
    for (const auto &file : {steady, once, often}) {
        const auto whole = read(file, start(file));
        CHECK(heard(whole, all) && std::abs(whole.length - 12) < .1);
        CHECK(heard(read(file, start(file), 0, 0, "highpass=f=300,lowpass=f=3400"), all));
        const auto section = read(file, start(file), 2, 6);
        CHECK(heard(section, {3, 5, 7}) && std::abs(section.length - 6) < .1);
    }

    // Matroska keeps the switch, and this one starts counting at 5 s.
    const auto moved = dir.filePath("moved.mkv");
    CHECK(ffmpeg({"-i", once, "-c", "copy", "-output_ts_offset", "5", moved}) && start(moved) > 4);
    CHECK(heard(read(moved, start(moved)), all) && heard(read(moved, start(moved), 6, 4), {7, 9}));

    // The picture starts first. Playback counts from it in every container.
    for (const auto &name : {"late.mkv", "late.mp4", "late.ts", "late.mpg"}) {
        const auto file = dir.filePath(name);
        CHECK(ffmpeg({"-f", "lavfi", "-i", "color=black:s=64x64:r=25:d=12", "-itsoffset", "1.6", "-f", "lavfi", "-i", tones(0, 10),
                      "-c:v", "mpeg2video", "-c:a", "mp2", file}));
        CHECK(heard(read(file, start(file)), {2.6, 4.6, 6.6, 8.6, 10.6}));
        CHECK(heard(read(file, start(file), 5, 5), {6.6, 8.6}));
        // FFmpeg succeeds without any sound in the section, with a moment of silence.
        const auto before = read(file, start(file), .2, 1);
        CHECK(before.length > 0 && before.length < .01 && before.sounds.isEmpty());
    }

    // Nothing recorded from 4.5 to 6.5 s.
    const auto gap = dir.filePath("gap.mkv");
    CHECK(ffmpeg({"-i", moved, "-c", "copy", "-bsf:a", "noise=drop=gte(pts*tb\\,4.5)*lte(pts*tb\\,6.5)", gap}));
    CHECK(heard(read(gap, start(gap)), {1, 3, 7, 9, 11}));

    // A section that ends within a sound has the same samples there as the whole file.
    const auto plain = dir.filePath("plain.wav");
    CHECK(ffmpeg({"-f", "lavfi", "-i", tones(0, 4), plain}));
    const auto whole = samples(plain).mid(rate / 2, rate * .75), section = samples(plain, {}, 1, .5, .75);
    CHECK(section.size() == whole.size() && section.size() == rate * .75);
    for (qsizetype i = 0; i < whole.size(); ++i) CHECK(std::abs(section.at(i) - whole.at(i)) < .0005);

    // Sound that is inverted in one channel is heard, but mono silences it. Every other track
    // keeps the samples it has in mono.
    for (const auto &[name, pan, mono, difference] : {
             std::tuple("mono.flac", "pan=mono|c0=c0", .5, 0.), std::tuple("stereo.flac", "pan=stereo|c0=c0|c1=c0", .5, 0.),
             std::tuple("inverted.flac", "pan=stereo|c0=c0|c1=-1*c0", 0., .5), std::tuple("left.flac", "pan=stereo|c0=c0", .25, .25),
             std::tuple("surround.flac", "pan=5.1|FC=c0", .146, 0.)}) {
        const auto file = dir.filePath(name);
        CHECK(ffmpeg({"-f", "lavfi", "-i", tones(0, 4), "-af", pan, file}));
        const auto usual = samples(file), both = samples(file, MediaExtraction::sumAndDifference(rate), 2);
        const auto loudest = samples(file, MediaExtraction::loudest(rate));
        CHECK(usual.size() == 4 * rate && both.size() == 2 * usual.size() && loudest.size() == usual.size());
        double peaks[3]{};
        for (qsizetype i = 0; i < usual.size(); ++i) {
            CHECK(std::abs(both.at(2 * i) - usual.at(i)) < 2.5 / 32768);
            peaks[0] = qMax(peaks[0], std::abs(both.at(2 * i)));
            peaks[1] = qMax(peaks[1], std::abs(both.at(2 * i + 1)));
            peaks[2] = qMax(peaks[2], std::abs(loudest.at(i)));
        }
        auto left = run("ffmpeg", QStringList{"-nostdin", "-v", "error"} +
            MediaExtraction::timedAudio({"-i", file, "-map", "0:a:0"}, 0, rate) + QStringList{"pipe:1"});
        auto right = run("ffmpeg", QStringList{"-nostdin", "-v", "error"} +
            MediaExtraction::timedAudio({"-i", file, "-map", "0:a:0"}, 0, rate, 0, 0, MediaExtraction::difference(rate)) + QStringList{"pipe:1"});
        CHECK(right.size() == left.size());
        QBuffer first(&left), second(&right);
        CHECK(first.open(QIODevice::ReadOnly) && second.open(QIODevice::ReadOnly));
        CHECK(MediaExtraction::faint(first) == (mono == 0) && first.seek(0) && MediaExtraction::cancelled(first, second) == (mono == 0));
        CHECK(std::abs(peaks[0] - mono) < .01 && std::abs(peaks[1] - difference) < .01 && std::abs(peaks[2] - qMax(mono, difference)) < .01);
    }
    // A switch from stereo to 5.1 keeps its times.
    CHECK(heard(read(once, start(once), 0, 0, MediaExtraction::loudest(rate)), all));

    // When a picture takes long to encode, FFmpeg can store the sound more than 10 s ahead of it. After
    // a seek to the picture, the sound before that is missing, unless FFmpeg starts further back. Only
    // missing sound is zero. A quiet moment isn't. Here the sound stays where it is, but plays 12 s later.
    const auto beside = dir.filePath("beside.mkv"), ahead = dir.filePath("ahead.mkv");
    CHECK(ffmpeg({"-f", "lavfi", "-i", "color=black:s=64x64:r=1:d=90", "-f", "lavfi", "-i", tones(0, 90), "-max_interleave_delta", "0", "-c:v", "mjpeg", "-c:a", "flac", beside}));
    CHECK(ffmpeg({"-i", beside, "-c", "copy", "-bsf:a", "setts=ts=TS+12/TB", "-max_interleave_delta", "1", ahead}));
    const auto section60 = [&](const QString &file, double back) { return samples(file, MediaExtraction::loudest(rate), 1, 60, 20, back); };
    const auto missing = [](const QList<double> &sound) {
        return double(std::find_if(sound.cbegin(), sound.cend(), [](double sample) { return sample > 0; }) - sound.cbegin()) / rate;
    };
    CHECK(missing(section60(beside, 0)) < .1 && missing(section60(ahead, 0)) > 10);
    const auto found = section60(ahead, 15);
    CHECK(found.size() == 20 * rate && missing(found) == 0);
    // Tones from 61 to 61.3 s, 63 to 63.3 s and so on. MKV rounds times to 1 ms, so look at the middle of each tenth.
    for (int tenth = 0; tenth < 200; ++tenth) {
        const auto part = found.mid((tenth * 10 + 2) * rate / 100, 6 * rate / 100);
        CHECK((*std::max_element(part.cbegin(), part.cend()) > .1) == (tenth / 10 % 2 == 1 && tenth % 10 < 3));
    }
    CHECK(MediaExtraction::furthestAhead(24) == 10 && MediaExtraction::furthestAhead(1) == 100 && MediaExtraction::furthestAhead(0) == 10);

    // An external track counts from its own start.
    CHECK(MediaExtraction::origin({{"external", ""}}, 3) == 3. && !MediaExtraction::origin({{"external", moved}}, 3));
    CHECK(heard(read(moved, {}), all) && heard(read(moved, {}, 6, 4), {7, 9}));
    return 0;
}
