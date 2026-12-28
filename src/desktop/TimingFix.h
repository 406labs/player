#pragma once
#include "DriftDetect.h"
#include "PlaybackStore.h"
#include <QString>
#include <optional>

// What a drift detection result means for one subtitle track. The main track's sync panel and
// the second subtitle both offer these fixes, each for its own track.
namespace TimingFix {
// Shorter videos and tracks with fewer lines don't give a clear enough answer to offer on their own.
constexpr double minimumDuration = 300;
constexpr int minimumLines = 40;
// The timing a detection result calls for, or none when the current one is as good. The summary
// says what was found either way.
std::optional<SubtitleTiming> propose(const DriftDetect::Result &result, const SubtitleTiming &current,
                                      bool pinned, QString &summary);
// One line for the offer, such as "These subtitles are 2.0 s late."
QString describe(const SubtitleTiming &next);
}
