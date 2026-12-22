#pragma once

#include "AudioEqualizer.h"

// The length and shape of a blend between two audio tracks, each in its own mpv player.
namespace Crossfade {
// Seconds to blend, or 0 when there is no room for an audible one. A track never blends
// for more than half of what is heard of it, so it finishes fading in before it fades out.
double length(int setting, double current, double next, double left);
// Equal power keeps the loudness even, but two tracks near full level then add up to more
// than full level. Linear fades never do, and dip slightly in the middle.
bool linear(int volume, const AudioEqualizer::Levels &levels);
// mpv filters placed by the track's own time, so pausing the track also pauses its fade.
// A fade in silences everything before its start.
QByteArray fadeIn(double start, double length, bool linear);
QByteArray fadeOut(double start, double length, bool linear);
// The sleep timer's fade to silence, placed after any blend.
QByteArray sleepOut(double start, double length);
}
