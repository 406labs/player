#include "MediaExtraction.h"
#include "WaveformBuffer.h"
#include <QDebug>
#include <functional>
#include <QElapsedTimer>
#include <QPointer>
#include <QTimer>

#define CHECK(test) do { if (!(test)) { qCritical("Failure at %d: %s", __LINE__, #test); return 1; } } while (0)

namespace {
bool same(double a, double b) { return std::abs(a - b) < .001; }

// Sound for 0.1 s at each whole ten seconds, and silence between.
QList<double> peaks(double start, double length) {
    QList<double> result;
    const auto first = qRound64(start * 100);
    for (qint64 i = first; i < first + qRound64(length * 100); ++i) result.append(i % 1000 < 10 ? .5 : 0);
    return result;
}

// Reads every piece a view asks for, and returns them in order.
QList<std::pair<double, double>> fill(std::optional<WaveformBuffer> &buffer, double from, double to) {
    QList<std::pair<double, double>> pieces;
    while (const auto piece = WaveformBuffer::next(buffer ? &*buffer : nullptr, from, to)) {
        pieces.append({piece->start, piece->end()});
        if (!buffer) buffer = WaveformBuffer{piece->start, {}, {}};
        if (piece->before) buffer->prepend(peaks(piece->start, piece->length));
        else buffer->append(peaks(piece->start, piece->length));
        if (pieces.size() > 5) break;
    }
    return pieces;
}

bool aligned(const WaveformBuffer &buffer) {
    const auto expected = peaks(buffer.start, buffer.end() - buffer.start);
    QList<double> sounds;
    for (double at = std::ceil(buffer.start / 10) * 10; at < buffer.end() - .001; at += 10) sounds.append(at);
    return buffer.bins == expected && buffer.onsets.size() == sounds.size() &&
        std::equal(sounds.cbegin(), sounds.cend(), buffer.onsets.cbegin(), same);
}

struct Read {
    MediaExtraction::Outcome outcome = MediaExtraction::Outcome::Failed;
    QByteArray data;
    int parts = 0;
    bool released = false;
};

Read stream(const QStringList &args, int idleMs) {
    QObject owner;
    MediaProcess *slot = nullptr;
    Read result;
    bool done = false;
    MediaExtraction::stream(&owner, slot, args, [&](const QByteArray &data) { result.data += data; ++result.parts; },
        [&](MediaExtraction::Outcome outcome) { result.outcome = outcome; result.released = !slot; done = true; }, idleMs);
    QElapsedTimer clock;
    clock.start();
    while (!done && clock.elapsed() < 20000) QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    MediaExtraction::stop(slot);
    return result;
}

void wait(const std::function<bool()> &until, int ms) {
    QElapsedTimer clock;
    clock.start();
    while (!until() && clock.elapsed() < ms) QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
}

// Stops a read, with a newer one starting in its place or not, and then lets its idle limit
// run out, as when its process takes longer to end than that limit on a drive that no longer
// answers. Returns how often the stopped read reported back, and what the newer one read.
std::pair<int, Read> stopped(bool newer) {
    QObject owner;
    MediaProcess *slot = nullptr;
    int calls = 0;
    const QStringList slow{"-re", "-f", "lavfi", "-i", "aevalsrc=0.5:s=8000:d=60", "-flush_packets", "1", "-f", "s16le", "pipe:1"};
    MediaExtraction::stream(&owner, slot, slow, [&](const QByteArray &) { ++calls; }, [&](MediaExtraction::Outcome) { ++calls; }, 20000);
    const QPointer<MediaProcess> old = slot;
    Read result;
    bool done = false;
    if (newer)
        MediaExtraction::stream(&owner, slot, QStringList{"-f", "lavfi", "-i", "aevalsrc=0.5:s=8000:d=1", "-f", "s16le", "pipe:1"},
            [&](const QByteArray &data) { result.data += data; ++result.parts; },
            [&](MediaExtraction::Outcome outcome) { result.outcome = outcome; result.released = !slot; done = true; }, 20000);
    else MediaExtraction::stop(slot);
    // The killed process hasn't ended yet, and its idle limit runs out first.
    if (old)
        for (auto *timer : old->findChildren<QTimer *>()) QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection);
    wait([&] { return newer ? done : !old; }, 20000);
    MediaExtraction::stop(slot);
    return {calls, result};
}
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    using Pieces = QList<std::pair<double, double>>;

    std::optional<WaveformBuffer> buffer;
    // The view comes first, then what follows it, then what precedes it.
    CHECK(fill(buffer, 62.4, 92.4) == (Pieces{{62, 138}, {30, 62}}));
    CHECK(aligned(*buffer) && buffer->covers(30, 138) && !buffer->covers(29, 40) && !buffer->covers(130, 139));
    CHECK(fill(buffer, 70, 100).isEmpty());
    // Moving on only reads what is missing.
    CHECK(fill(buffer, 90, 120) == (Pieces{{138, 165}}));
    CHECK(fill(buffer, 20, 50) == (Pieces{{20, 30}, {0, 20}}));
    CHECK(fill(buffer, 0, 30).isEmpty());
    CHECK(aligned(*buffer) && buffer->start == 0 && same(buffer->end(), 165));
    // The view can stop short, as after a timeout, and is completed from there.
    buffer = WaveformBuffer{100, peaks(100, 12.34), {}};
    CHECK(buffer->touches(105, 135) && !buffer->touches(20, 50));
    CHECK(fill(buffer, 105, 135) == (Pieces{{112.34, 180}, {75, 100}}));
    CHECK(aligned(*buffer));
    // A buffer stays bounded, and keeps the end that is on screen.
    for (double at = 105; at < 900; at += 25) {
        fill(buffer, at, at + 120);
        CHECK(buffer->covers(qMax(0., at - 120), at + 240) && buffer->bins.size() <= 45000 && aligned(*buffer));
    }
    for (double at = 800; at >= 0; at -= 25) {
        fill(buffer, at, at + 120);
        CHECK(buffer->covers(qMax(0., at - 120), at + 240) && buffer->bins.size() <= 45000 && aligned(*buffer));
    }

    // Slow input takes longer than the limit, but never stays quiet for that long.
    using MediaExtraction::Outcome;
    const QStringList output{"-flush_packets", "1", "-f", "s16le", "pipe:1"};
    const auto slow = stream(QStringList{"-re", "-f", "lavfi", "-i", "aevalsrc=0.5:s=8000:d=4"} + output, 1500);
    CHECK(slow.outcome == Outcome::Finished && slow.released && slow.data.size() == 64000 && slow.parts > 3);
    // One second of sound, then nothing for a minute. What arrived is kept.
    const auto stuck = stream(QStringList{"-re", "-f", "lavfi", "-i", "aevalsrc=0.5:s=8000:d=4,asetpts=if(gt(T\\,1)\\,PTS+60/TB\\,PTS)"} + output, 1500);
    CHECK(stuck.outcome == Outcome::TimedOut && stuck.released && stuck.data.size() >= 8000 && stuck.data.size() < 32000);
    const auto missing = stream({"-i", "missing file", "-f", "s16le", "pipe:1"}, 5000);
    CHECK(missing.outcome == Outcome::Failed && missing.released && missing.data.isEmpty());
    // A stopped read never reports back, even if its idle limit runs out before its process ends.
    const auto [alone, nothing] = stopped(false);
    CHECK(alone == 0);
    const auto [replaced, newer] = stopped(true);
    CHECK(replaced == 0 && newer.outcome == Outcome::Finished && newer.released && newer.data.size() == 16000);
    return 0;
}
