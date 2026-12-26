#pragma once
#include <QByteArray>
#include <array>

struct AudioSpectrum {
    static constexpr int sampleRate = 12000;
    static constexpr int window = 512;
    std::array<float, 32> bands{};
    float bass = 0, mid = 0, level = 0;

    // A centered window of signed 16-bit little-endian source samples in two channels, the
    // mono sum and what it cancels out. Each value comes from the louder one.
    static AudioSpectrum measure(const QByteArray &pcm, int center);

private:
    static AudioSpectrum measure(const QByteArray &pcm, int center, int channel);
};
