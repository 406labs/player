#include "AudioVisualizer.h"
#include "MediaExtraction.h"
#include <algorithm>
#include <cmath>

AudioVisualizer::AudioVisualizer() {
    setOpaquePainting(true);
    timer.setInterval(33);
    connect(&timer, &QTimer::timeout, this, &AudioVisualizer::advance);
    connect(this, &AudioVisualizer::styleChanged, this, [this] { update(); });
    connect(this, &AudioVisualizer::intensityChanged, this, [this] { update(); });
    connect(this, &AudioVisualizer::titleChanged, this, [this] { update(); });
    connect(this, &AudioVisualizer::runningChanged, this, [this] { update(); });
    // A stationary sample for the previews in Settings.
    spectrum.level = spectrum.mid = spectrum.bass = .55f;
    for (int i = 0; i < int(spectrum.bands.size()); ++i)
        spectrum.bands[i] = .47f + .2f * std::sin(i * .65) + .17f * std::sin(i * 2.7);
}

AudioVisualizer::~AudioVisualizer() {
    MediaExtraction::stop(decoder);
}

void AudioVisualizer::setPlayer(Playback *value) {
    if (value == playback) return;
    if (playback) disconnect(playback, nullptr, this, nullptr);
    playback = value;
    if (playback) {
        spectrum = {};
        connect(playback, &Playback::tracksChanged, this, &AudioVisualizer::refreshTrack);
        connect(playback, &Playback::mediaChanging, this, [this] { setRunning(false); });
    }
    refreshTrack();
}

void AudioVisualizer::setColors(AudioPalette *value) {
    if (value == tones) return;
    if (tones) disconnect(tones, nullptr, this, nullptr);
    tones = value;
    if (tones) connect(tones, &AudioPalette::changed, this, [this] { update(); });
    update();
}

void AudioVisualizer::refreshTrack() {
    const auto next = playback && playback->loaded && !playback->hasVideo
        ? MediaExtraction::input(playback->path(), MediaExtraction::selectedTrack(playback->audioTracks), true)
        : QStringList{};
    if (next == input) return;
    input = next;
    MediaExtraction::stop(decoder);
    samples.clear();
    pending = start = position = -1;
    spectrum = {};
    if (running()) advance();
    else update();
}

void AudioVisualizer::setRunning(bool active) {
    if (active == running()) return;
    if (active) {
        position = -1;
        timer.start();
        advance();
    } else {
        timer.stop();
        MediaExtraction::stop(decoder);
        pending = -1;
    }
    emit runningChanged();
}

void AudioVisualizer::requestSamples(double at) {
    // Keep a bounded window, independent of track length. A seek outside a pending
    // request cancels it. Refresh just before the end so the next frame is ready.
    constexpr int seconds = 30;
    if (pending >= 0) {
        if (at >= pending && at < pending + seconds) return;
        MediaExtraction::stop(decoder);
        pending = -1;
    }
    if (input.isEmpty() || at < 0) return;
    if (start >= 0 && at >= start && at < start + seconds - 1) return;
    pending = std::max(0., at - .2);
    const auto track = MediaExtraction::selectedTrack(playback->audioTracks);
    const auto args = MediaExtraction::timedAudio(input, MediaExtraction::origin(track, playback->startTime()),
                                                  AudioSpectrum::sampleRate, pending, seconds,
                                                  MediaExtraction::sumAndDifference(AudioSpectrum::sampleRate), 2) << "pipe:1";
    MediaExtraction::extract(this, decoder, args, [this](const QByteArray &pcm) {
        // Also remember a failed range. Missing FFmpeg must not trigger a retry every frame.
        samples = pcm;
        start = pending;
        pending = -1;
    }, 10000);
}

void AudioVisualizer::advance() {
    if (!playback || !playback->loaded || playback->hasVideo || playback->paused) return;
    if (position != playback->position) {
        position = playback->position;
        positionClock.restart();
    }
    time = position + std::min(.25, positionClock.elapsed() / 1000.) * playback->speed();
    progress = playback->duration > 0 ? std::clamp(time / playback->duration, 0., 1.) : 0;
    const double at = time - playback->audioDelay;
    if (std::abs(at - lastSampleTime) > .3) spectrum = {};
    lastSampleTime = at;
    requestSamples(at);
    const double sample = (at - start) * AudioSpectrum::sampleRate;
    auto next = sample >= 0 && sample < samples.size() / 4
        ? AudioSpectrum::measure(samples, int(sample)) : AudioSpectrum{};
    // Fast attack, slower release so transient peaks remain visible.
    const auto smooth = [](float previous, float value) { return std::max(previous * .78f, value); };
    next.bass = smooth(spectrum.bass, next.bass);
    next.mid = smooth(spectrum.mid, next.mid);
    next.level = smooth(spectrum.level, next.level);
    for (size_t i = 0; i < next.bands.size(); ++i)
        next.bands[i] = smooth(spectrum.bands[i], next.bands[i]);
    spectrum = next;
    emit frameChanged();
    update();
}
