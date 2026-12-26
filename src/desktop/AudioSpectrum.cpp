#include "AudioSpectrum.h"
#include <QtEndian>
#include <algorithm>
#include <cmath>
#include <complex>

AudioSpectrum AudioSpectrum::measure(const QByteArray &pcm, int center) {
    auto result = measure(pcm, center, 0);
    const auto other = measure(pcm, center, 1);
    for (size_t i = 0; i < result.bands.size(); ++i) result.bands[i] = std::max(result.bands[i], other.bands[i]);
    result.bass = std::max(result.bass, other.bass);
    result.mid = std::max(result.mid, other.mid);
    result.level = std::max(result.level, other.level);
    return result;
}

AudioSpectrum AudioSpectrum::measure(const QByteArray &pcm, int center, int channel) {
    AudioSpectrum result;
    if (center < 0 || center >= pcm.size() / 4) return result;
    using Sample = std::complex<float>;
    constexpr float tau = 6.28318530718f;
    static const auto taper = [] {
        std::array<float, window> values;
        for (int i = 0; i < window; ++i)
            values[i] = .5f - .5f * std::cos(tau * i / (window - 1));
        return values;
    }();

    // Radix-2 FFT in bit-reversed input order, with a Hann window to limit leakage.
    std::array<Sample, window> bins{};
    float power = 0;
    for (int i = 0, j = 0; i < window; ++i) {
        const int index = center + i - window / 2;
        if (index >= 0 && index < pcm.size() / 4) {
            const float v = qFromLittleEndian<qint16>(pcm.constData() + 4 * index + 2 * channel) / 32768.f;
            bins[j] = v * taper[i];
            power += v * v;
        }
        int bit = window / 2;
        while (j & bit) { j ^= bit; bit >>= 1; }
        j ^= bit;
    }
    for (int n = 2; n <= window; n *= 2) {
        const Sample step = std::polar(1.f, -tau / n);
        for (int base = 0; base < window; base += n) {
            Sample factor = 1;
            for (int j = base; j < base + n / 2; ++j) {
                const Sample other = bins[j + n / 2] * factor;
                bins[j + n / 2] = bins[j] - other;
                bins[j] += other;
                factor *= step;
            }
        }
    }
    result.level = std::min(1.f, 4.f * std::sqrt(power / window));
    for (int i = 0; i < int(result.bands.size()); ++i) {
        const int low = int(std::exp2(i / 4.f));
        const int high = std::max(low + 1, int(std::exp2((i + 1) / 4.f)));
        float peak = 0;
        for (int j = low; j < high; ++j) peak = std::max(peak, std::abs(bins[j]));
        // Log scale, with a floor near -60 dB.
        const float value = std::clamp(1.f + std::log10(peak * 4 / window + 1.e-6f) / 3.f, 0.f, 1.f);
        result.bands[i] = value;
        if (i < 11) result.bass = std::max(result.bass, value);
        else if (i < 24) result.mid = std::max(result.mid, value);
    }
    return result;
}
