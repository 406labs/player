#include "TimingFix.h"
#include <QCoreApplication>
#include <QDebug>
#include <cmath>

#define CHECK(test) do { if (!(test)) { qCritical() << __LINE__ << #test; return 1; } } while (false)

static DriftDetect::Result found(double rate, double offset, QList<DriftDetect::Jump> jumps = {}) {
    DriftDetect::Result result;
    result.outcome = DriftDetect::Outcome::Found;
    result.rate = rate;
    result.offset = offset;
    result.jumps = jumps;
    return result;
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QString summary;

    // Subtitles 2 s late move 2 s earlier, and say so.
    auto next = TimingFix::propose(found(1, -2), {}, false, summary);
    CHECK(next && std::abs(next->offset + 2) < 1e-9 && next->rate == 1 && next->shifts.isEmpty());
    CHECK(summary == "No drift found. The offset now matches the audio.");
    CHECK(TimingFix::describe(*next) == "These subtitles are 2.0 s late.");
    CHECK(TimingFix::describe({1.5, 1, {}}) == "These subtitles are 1.5 s early.");

    // Corrections build on the track's own timing, never on another track's.
    SubtitleTiming moved{-1, 1, {}};
    next = TimingFix::propose(found(1, -2), moved, false, summary);
    CHECK(next && std::abs(next->offset + 2) < 1e-9);
    CHECK(!TimingFix::propose(found(1, -1.1), moved, false, summary) && summary == "These subtitles already match the audio.");

    // Drift and jumps.
    next = TimingFix::propose(found(.975, -1), {}, true, summary);
    CHECK(next && next->rate == .975 && summary.startsWith("Drift detected (0.9750×).") && summary.endsWith("The pinned line stayed in place."));
    CHECK(TimingFix::describe(*next) == "These subtitles drift 2.5% from the audio.");
    next = TimingFix::propose(found(1, 0, {{100, 3}, {200, -3}}), {}, false, summary);
    CHECK(next && next->shifts.size() == 2 && summary == "No drift found. Fixed 2 jump(s) where this release was edited differently.");
    CHECK(TimingFix::describe(*next).startsWith("These subtitles jump out of sync"));

    // Nothing clear, nothing offered.
    CHECK(!TimingFix::propose({}, {}, false, summary) && summary.startsWith("Couldn't find a clear timing"));
    return 0;
}
