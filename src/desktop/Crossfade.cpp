#include "Crossfade.h"
#include <algorithm>

double Crossfade::length(int setting, double current, double next, double left) {
    const double seconds = std::min({double(setting), current / 2, next / 2, left});
    return seconds >= .5 ? seconds : 0;
}

bool Crossfade::linear(int volume, const AudioEqualizer::Levels &levels) {
    // mpv's volume is cubic, so 89% leaves the 3 dB that equal power can add. The
    // equalizer raises a boosted track to full level at lower volumes too.
    return volume > 89 || std::any_of(levels.begin(), levels.end(), [](int level) { return level > 0; });
}

static QByteArray fade(const char *label, const char *type, double start, double length, bool linear) {
    // Integer samples would lose detail in the quiet part.
    return "@" + QByteArray(label) + ":lavfi=[aformat=sample_fmts=fltp|dblp,afade=t=" + type +
           ":st=" + QByteArray::number(start, 'f', 6) + ":d=" + QByteArray::number(length, 'f', 6) +
           ":curve=" + (linear ? "tri" : "qsin") + "]";
}

QByteArray Crossfade::fadeIn(double start, double length, bool linear) { return fade("fadein", "in", start, length, linear); }
QByteArray Crossfade::fadeOut(double start, double length, bool linear) { return fade("fadeout", "out", start, length, linear); }
QByteArray Crossfade::sleepOut(double start, double length) { return fade("sleepfade", "out", start, length, false); }
