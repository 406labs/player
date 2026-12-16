#pragma once
#include <QByteArray>
#include <array>

struct AudioSpectrum {
    static constexpr int sampleRate = 12000;
    static constexpr int window = 512;
    std::array<float, 32> bands{};
    float bass = 0, mid = 0, level = 0;

    // A centered window of mono, signed 16-bit little-endian source samples.
    static AudioSpectrum measure(const QByteArray &pcm, int center);
};
