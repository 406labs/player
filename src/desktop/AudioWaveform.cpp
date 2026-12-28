#include "AudioWaveform.h"
#include "MediaExtraction.h"
#include "Playback.h"
#include <QtEndian>
#include <algorithm>
#include <cmath>
#include <utility>

using namespace MediaExtraction;

AudioWaveform::AudioWaveform(Playback &player) : player(player) {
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
    reading.reset();
}

void AudioWaveform::clear() {
    stop();
    cache.clear();
    failure.reset();
    back = 0;
    key.clear();
    message.clear();
    emit changed();
}

void AudioWaveform::say(const QString &text) {
    if (message == text) return;
    message = text;
    emit changed();
}

// The part of the file on screen. Its audio offset only moves the drawing.
std::pair<double, double> AudioWaveform::view() const {
    const double from = qMax(0., desiredStart - delay);
    return {from, qMax(from, desiredStart - delay + desiredSpan)};
}

bool AudioWaveform::visible() const {
    const auto [from, to] = view();
    return !cache.isEmpty() && cache.constLast().covers(from, to);
}

// Whether this piece, or most of the view it's for, lies in the part that couldn't be read.
bool AudioWaveform::failed(const WaveformBuffer::Piece &piece, bool fresh) const {
    if (!failure) return false;
    const auto [from, to] = view();
    const double time = fresh ? (from + to) / 2 : piece.before ? piece.end() - WaveformBuffer::step : piece.start;
    return time > failure->start - WaveformBuffer::step / 2 && time < failure->end;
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
        failure.reset();
        back = 0;
        message.clear();
        emit changed();
    }
    if (key.isEmpty()) {
        message = tr("Choose an audio track to see a waveform.");
        emit changed();
        return;
    }
    const auto [from, to] = view();
    // The most recently used buffer is drawn and extended. Prefer one with the whole view.
    qsizetype found = -1;
    for (auto i = cache.size() - 1; i >= 0; --i) {
        if (cache.at(i).covers(from, to)) { found = i; break; }
        if (found < 0 && cache.at(i).touches(from, to)) found = i;
    }
    const bool last = found >= 0 && found == cache.size() - 1;
    if (last && visible()) say({});
    if (reading) {
        // Carry on if the view is in the piece being read, together with what it extends.
        const auto &piece = reading->piece;
        const bool useful = reading->fresh ? found < 0 && from >= piece.start && to <= piece.end() :
            last && (visible() || (piece.before ? from >= piece.start && to <= cache.constLast().end()
                                                : from >= cache.constLast().start && to <= piece.end()));
        if (useful) return;
        cancel();
    }
    if (found >= 0 && !last) {
        cache.move(found, cache.size() - 1);
        emit changed();
        if (visible()) say({});
    }
    const auto piece = WaveformBuffer::next(found < 0 ? nullptr : &cache.constLast(), from, to);
    if (!piece) return;
    if (failed(*piece, found < 0) && failure->since.elapsed() < 5000) {
        if (!visible()) say(failure->text);
        return;
    }
    reading = Reading{*piece, found < 0, {}, {}};
    debounce.start(120);
}

void AudioWaveform::decode() {
    if (!reading) return;
    const auto track = selectedTrack(player.audioTracks);
    const auto args = input(player.mediaPath(), track, true);
    if (args.isEmpty()) {
        reading.reset();
        say(tr("Select a local audio track."));
        return;
    }
    if (!visible()) say(failed(reading->piece, reading->fresh) ? failure->text : tr("Reading audio…"));
    published.start();
    const auto &piece = reading->piece;
    // Storage can be slow, and in some containers FFmpeg reads the picture too to reach the sound.
    MediaExtraction::stream(this, process, timedAudio(args, origin(track, player.startTime()), 8000, piece.start, piece.length, loudest(8000), 1, back)
            << "-flush_packets" << "1" << "pipe:1",
        [this](const QByteArray &data) {
            receive(data);
            if (published.elapsed() >= 200) publish();
        },
        [this](Outcome outcome) { finish(outcome); }, back > 0 ? 30000 : 20000); // It has more to read from further back.
}

// One absolute peak per 10 ms.
void AudioWaveform::receive(const QByteArray &data) {
    reading->rest += data;
    const auto &samples = reading->rest;
    qsizetype offset = 0;
    for (; offset + 160 <= samples.size(); offset += 160) {
        double value = 0;
        for (int j = 0; j < 160; j += 2)
            value = qMax(value, std::abs(int(qFromLittleEndian<qint16>(samples.constData() + offset + j))) / 32768.);
        reading->bins.append(value);
    }
    reading->rest.remove(0, offset);
}

// Whether the piece has its beginning. When the sound is stored too far ahead of the picture
// for FFmpeg to find it there, the piece is read again from further back. The rest of the
// track is then read that way at once, so a gap or an early end doesn't double every read.
bool AudioWaveform::begun(bool complete) {
    if (debounce.isActive()) return false;
    if (reading->checked) return true;
    const auto &bins = reading->bins;
    const auto missing = std::find_if(bins.cbegin(), bins.cend(), [](double bin) { return bin > 0; }) - bins.cbegin();
    // The first packet after a seek can start a moment late.
    const bool late = missing > 10;
    if (missing == bins.size() && !late && !complete) return false;
    if ((late || missing == bins.size()) && !back && reading->piece.start > 0) {
        MediaExtraction::stop(process);
        back = furthestAhead(player.frameRate());
        reading = Reading{reading->piece, reading->fresh, {}, {}};
        debounce.start(0);
        return false;
    }
    return reading->checked = true;
}

// Shows what has arrived. Sound before the buffer can only join it once it's complete.
void AudioWaveform::publish(bool complete) {
    published.start();
    if (!begun(complete) || reading->piece.before || reading->bins.isEmpty()) return;
    if (reading->fresh) {
        cache.append(WaveformBuffer{reading->piece.start, {}, {}});
        if (cache.size() > 4) cache.removeFirst();
        reading->fresh = false;
    }
    cache.last().append(reading->bins);
    reading->bins.clear();
    if (visible()) message.clear();
    emit changed();
}

void AudioWaveform::finish(Outcome outcome) {
    publish(outcome == Outcome::Finished);
    if (debounce.isActive()) return; // To read the piece again.
    // Without any sound in the file there, as before a late start, the piece is silent.
    if (outcome == Outcome::Finished && reading->fresh && reading->piece.start < player.duration) {
        reading->bins = QList<double>(qRound64(reading->piece.length / WaveformBuffer::step));
        publish();
    }
    const auto done = *std::exchange(reading, std::nullopt);
    const auto &piece = done.piece;
    if (outcome == Outcome::Finished && !done.fresh) {
        if (failure && piece.start < failure->end && piece.end() > failure->start) failure.reset();
        // The track can end before the piece does. What follows is known to be silent.
        auto &buffer = cache.last();
        const auto length = qRound64((done.piece.before ? buffer.start - done.piece.start : done.piece.end() - buffer.end()) / WaveformBuffer::step);
        if (done.piece.before) {
            auto bins = done.bins;
            bins.resize(length);
            buffer.prepend(bins);
        } else if (length > 0) buffer.append(QList<double>(length));
        emit changed();
        // Read the margins next, or catch up with a view that moved meanwhile.
        if (desiredSpan > 0) waveform(desiredStart, desiredSpan);
        return;
    }
    // What has arrived before the failure is on screen.
    Failure part{piece.before || done.fresh ? piece.start : cache.constLast().end(), piece.end(),
        outcome == Outcome::TimedOut ? tr("Reading the audio is taking too long. Check the drive or network connection.")
                                     : tr("No audio waveform in this range. Try another section or audio track."), {}};
    if (failure && part.start <= failure->end && part.end >= failure->start) {
        part.start = qMin(part.start, failure->start);
        part.end = qMax(part.end, failure->end);
    }
    part.since.start();
    failure = part;
    if (!visible()) say(failure->text);
}

QVariantList AudioWaveform::peaks(double start, double span, int count) const {
    QVariantList result;
    if (cache.isEmpty() || !std::isfinite(start) || !std::isfinite(span) || span <= 0) return result;
    const auto &buffer = cache.constLast();
    const auto &bins = buffer.bins;
    count = std::clamp(count, 1, 2000);
    const double step = span * 100 / count;
    const double begin = (start - buffer.start - player.audioDelay) * 100;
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
