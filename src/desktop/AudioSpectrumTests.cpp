#include "AudioSpectrum.h"
#include <QtEndian>
#include <algorithm>
#include <cmath>
#include <cstdio>

int main() {
    using Spectrum = AudioSpectrum;
    QByteArray pcm(4 * Spectrum::sampleRate, 0);
    auto check = [](bool ok, const char *description) {
        if (!ok) std::fprintf(stderr, "FAIL %s\n", description);
        return ok;
    };
    auto tone = [&](int bin, int channel = 0) {
        pcm.fill(0);
        for (int i = 0; i < Spectrum::sampleRate / 2; ++i) {
            const auto sample = qint16(14000 * std::sin(6.28318530718 * i * bin / Spectrum::window));
            qToLittleEndian(sample, pcm.data() + i * 4 + channel * 2);
        }
        return Spectrum::measure(pcm, Spectrum::window);
    };
    const auto low = tone(4), high = tone(32);
    bool ok = check(low.bass > .7 && low.mid < .1 && low.level > .7, "bass energy");
    ok &= check(high.mid > .7 && high.bass < .1 && high.level > .7, "midrange energy");
    const auto cancelled = tone(4, 1);
    ok &= check(cancelled.level == low.level && cancelled.bass == low.bass && cancelled.bands == low.bands,
                "sound that mono cancels out looks the same");
    const auto silent = Spectrum::measure(pcm, Spectrum::sampleRate * 3 / 4);
    ok &= check(silent.level == 0 && *std::max_element(silent.bands.begin(), silent.bands.end()) == 0,
                "silence after a seek");
    ok &= check(Spectrum::measure(pcm, 0).level > 0 && Spectrum::measure(pcm, -1).level == 0 &&
                Spectrum::measure(pcm, Spectrum::sampleRate).level == 0 &&
                Spectrum::measure({}, 0).level == 0, "window boundaries and unavailable audio");
    return ok ? 0 : 1;
}
