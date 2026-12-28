#include "TimingFix.h"
#include <QCoreApplication>
#include <algorithm>
#include <cmath>

namespace {
// The sync panel showed these first, so they keep its context.
QString tr(const char *text, int n = -1) {
    return QCoreApplication::translate("SubtitleSync", text, nullptr, n);
}
}

std::optional<SubtitleTiming> TimingFix::propose(const DriftDetect::Result &result, const SubtitleTiming &current,
                                                 bool pinned, QString &summary) {
    if (result.outcome == DriftDetect::Outcome::Unclear) {
        summary = tr("Couldn't find a clear timing in the audio. Pin a line and match a second one instead.");
        return {};
    }
    // Any offset from where line ends meet speech ends to where line starts meet
    // speech starts fits the audio: keep the author's lead-in, moving no further than
    // needed. Each stretch between jumps gets the same leeway, so a jump that only
    // brings early lines closer to their words isn't worth fixing.
    const auto placement = DriftDetect::settle(result, current.offset);
    double moved = placement.offset - current.offset, furthest = std::abs(moved);
    for (const auto &jump : placement.jumps) furthest = std::max(furthest, std::abs(moved += jump.delta));
    if (std::abs(result.rate - current.rate) < .0005 && furthest < .3 &&
        std::none_of(placement.jumps.cbegin(), placement.jumps.cend(), [](const auto &jump) { return std::abs(jump.delta) >= .2; })) {
        // Within what onset matching can tell apart from the subtitle author's own timing.
        summary = tr("These subtitles already match the audio.");
        return {};
    }
    auto next = current;
    const bool drift = std::abs(result.rate - 1) >= .0005;
    next.rate = drift ? result.rate : 1;
    next.offset = placement.offset;
    // Jumps where this release was edited differently become shifts from a line onward.
    for (const auto &jump : placement.jumps) next.shiftFollowing(jump.cueStart, jump.delta);
    const int jumps = int(placement.jumps.size());
    summary = drift && jumps ? tr("Drift detected (%1×), with %n jump(s) where this release was edited differently.", jumps).arg(next.rate, 0, 'f', 4) :
        drift ? tr("Drift detected (%1×).").arg(next.rate, 0, 'f', 4) :
        jumps ? tr("No drift found. Fixed %n jump(s) where this release was edited differently.", jumps) :
        tr("No drift found. The offset now matches the audio.");
    if (pinned) summary += ' ' + tr("The pinned line stayed in place.");
    return next;
}

QString TimingFix::describe(const SubtitleTiming &next) {
    const double drift = std::abs(next.rate - 1) * 100;
    const int jumps = int(next.shifts.size());
    return drift >= .05 ? tr("These subtitles drift %1% from the audio.").arg(drift, 0, 'f', 1) :
        jumps ? tr("These subtitles jump out of sync in %n place(s).", jumps) :
        next.offset < 0 ? tr("These subtitles are %1 s late.").arg(-next.offset, 0, 'f', 1)
                        : tr("These subtitles are %1 s early.").arg(next.offset, 0, 'f', 1);
}
