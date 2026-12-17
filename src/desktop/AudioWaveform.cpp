#include "AudioWaveform.h"
#include "MediaExtraction.h"
#include "Playback.h"
#include <QtEndian>
#include <algorithm>
#include <cmath>

using namespace MediaExtraction;

AudioWaveform::AudioWaveform(Playback &player, double reach) : player(player), reach(reach) {
    connect(&player, &Playback::mediaChanging, this, &AudioWaveform::clear);
    connect(&player, &Playback::tracksChanged, this, &AudioWaveform::refresh);
    connect(&player, &Playback::changed, this, &AudioWaveform::refresh);
    debounce.setSingleShot(true);
    connect(&debounce, &QTimer::timeout, this, &AudioWaveform::decode);
}

AudioWaveform::~AudioWaveform() { MediaExtraction::stop(process); }

void AudioWaveform::refresh() {
    if (desiredSpan <= 0 || (key == player.audioKey && delay == player.audioDelay)) return;
    const bool moved = delay != player.audioDelay;
    waveform(desiredStart, desiredSpan);
    if (moved) emit changed();
}

void AudioWaveform::stop() {
    desiredSpan = 0;
    cancel();
}

void AudioWaveform::cancel() {
    debounce.stop();
    MediaExtraction::stop(process);
    pending.reset();
}

void AudioWaveform::clear() {
    stop();
    cache.clear();
    key.clear();
    message.clear();
    emit changed();
}

void AudioWaveform::waveform(double start, double span) {
    if (!std::isfinite(start) || !std::isfinite(span) || span <= 0 || !std::isfinite(player.audioDelay)) return;
    desiredStart = qMax(0., start);
    desiredSpan = std::clamp(span, 2., 120.);
    delay = player.audioDelay;
    if (key != player.audioKey) {
        cancel();
        key = player.audioKey;
        cache.clear();
        message.clear();
        emit changed();
    }
    if (key.isEmpty()) {
        message = tr("Choose an audio track to see a waveform.");
        emit changed();
        return;
    }
    // Keep the most recently used buffer visible while fetching the next one.
    const double from = desiredStart - delay, to = from + desiredSpan;
    const double margin = desiredSpan * reach;
    for (auto i = cache.size(); i > 0; --i) {
        const auto range = cache.at(i - 1).range;
        if (!range.covers(from, to)) continue;
        const bool reused = i != cache.size();
        if (reused) cache.move(i - 1, cache.size() - 1);
        if (range.covers(from - margin, to + margin)) {
            cancel();
            const bool notify = reused || !message.isEmpty();
            message.clear();
            if (notify) emit changed();
            return;
        }
        if (reused) emit changed();
        break;
    }
    if (pending && pending->covers(from, to)) return;
    cancel();
    // Covers one visible range on either side.
    pending = Range{std::floor(qMax(0., from - desiredSpan) / 15.) * 15.,
                    std::clamp(desiredSpan * 3 + 15, 60., 390.)};
    debounce.start(120);
}

void AudioWaveform::decode() {
    if (!pending) return;
    const auto args = input(player.mediaPath(), selectedTrack(player.audioTracks), true);
    if (args.isEmpty()) {
        pending.reset();
        message = tr("Select a local audio track.");
        emit changed();
        return;
    }
    const auto range = *pending;
    message = tr("Reading audio…");
    emit changed();
    extract(this, process, QStringList{"-ss", QString::number(range.start, 'f', 3)} + args +
            // Raw samples carry no times. Fill a late start or gap with silence so that
            // each sample's place gives its time.
            QStringList{"-t", QString::number(range.length), "-vn", "-af", "aresample=async=1:first_pts=0", "-ac", "1", "-ar", "8000", "-f", "s16le", "pipe:1"},
            [this, range](const QByteArray &data) {
        pending.reset();
        Buffer buffer{range, {}, {}};
        auto &bins = buffer.bins;
        bins.reserve(data.size() / 160);
        // One absolute peak per 10 ms. Keep only these and the loud edges for snapping.
        double peak = 0;
        for (qsizetype offset = 0; offset + 160 <= data.size(); offset += 160) {
            double value = 0;
            for (int j = 0; j < 160; j += 2)
                value = qMax(value, std::abs(int(qFromLittleEndian<qint16>(data.constData() + offset + j))) / 32768.);
            bins.append(value);
            peak = qMax(peak, value);
        }
        int quiet = 5;
        for (int i = 0; i < bins.size(); ++i) {
            if (bins.at(i) < qMax(.025, peak * .18)) ++quiet;
            else {
                if (quiet >= 5) buffer.onsets.append(range.start + .01 * i);
                quiet = 0;
            }
        }
        if (bins.isEmpty()) {
            message = tr("No audio waveform in this range. Try another section or audio track.");
        } else {
            cache.append(std::move(buffer));
            if (cache.size() > 4) cache.removeFirst();
            message.clear();
            // The view may have moved toward the edge of this buffer meanwhile.
            if (desiredSpan > 0) waveform(desiredStart, desiredSpan);
        }
        emit changed();
    }, 10000);
}

QVariantList AudioWaveform::peaks(double start, double span, int count) const {
    QVariantList result;
    if (cache.isEmpty() || !std::isfinite(start) || !std::isfinite(span) || span <= 0) return result;
    const auto &buffer = cache.constLast();
    const auto &bins = buffer.bins;
    count = std::clamp(count, 1, 2000);
    const double step = span * 100 / count;
    const double begin = (start - buffer.range.start - player.audioDelay) * 100;
    for (int i = 0; i < count; ++i) {
        double peak = 0;
        const auto from = int(std::clamp(std::floor(begin + i * step), 0., double(bins.size())));
        const auto to = int(std::clamp(std::ceil(begin + (i + 1) * step), 0., double(bins.size())));
        for (int j = from; j < to; ++j) peak = qMax(peak, bins.at(j));
        result.append(peak);
    }
    return result;
}

QList<double> AudioWaveform::soundsAround(double time) const {
    QList<double> result;
    if (cache.isEmpty()) return result;
    const double offset = player.audioDelay;
    const auto &onsets = cache.constLast().onsets;
    const auto it = std::lower_bound(onsets.cbegin(), onsets.cend(), time - offset);
    if (it != onsets.cend()) result.append(*it + offset);
    if (it != onsets.cbegin()) result.append(*std::prev(it) + offset);
    return result;
}

double AudioWaveform::snap(double delta, double tolerance) const {
    double result = delta;
    for (const double sound : soundsAround(player.position - delta)) {
        const double exact = player.position - sound;
        if (qAbs(exact - delta) < tolerance) {
            tolerance = qAbs(exact - delta);
            result = exact;
        }
    }
    return result;
}
