#include "AudioEqualizer.h"
#include <QtMinMax>
#include <cmath>
#include <mpv/client.h>
#include <vector>
extern "C" {
#include <libavutil/channel_layout.h>
#include <libswresample/swresample.h>
}

namespace {
constexpr int centers[] = {60, 250, 1000, 3500, 10000};

struct Speakers {
    AVChannelLayout layout{};
    QByteArray text;
    // mpv uses FFmpeg's names, but marks the channel order of some Linux devices.
    explicit Speakers(const QByteArray &name) : text(QByteArray(name).replace("(alsa)", "")) {
        if (av_channel_layout_from_string(&layout, text.constData()) < 0) layout = {};
    }
    ~Speakers() { av_channel_layout_uninit(&layout); }
    Speakers(const Speakers &) = delete;
    Speakers &operator=(const Speakers &) = delete;
    bool known() const { return layout.order == AV_CHANNEL_ORDER_NATIVE; }
    int count() const { return layout.nb_channels; }
    int find(int channel) const { return av_channel_layout_index_from_channel(&layout, AVChannel(channel)); }
    int channel(int index) const { return av_channel_layout_channel_from_index(&layout, unsigned(index)); }
    QByteArray name(int index) const {
        char text[16] = {};
        av_channel_name(text, sizeof text, AVChannel(channel(index)));
        return text;
    }
};
}

QByteArray AudioEqualizer::mixdown(const QByteArray &from, const QByteArray &to) {
    const Speakers in(from), out(to);
    if (from == to || !in.known() || !out.known()) return {};
    // mpv can switch to a track with other surround speakers without an event. In stereo and
    // mono, every speaker is mixed at a level of its own, so name them all: pan skips those
    // that a track lacks.
    const Speakers all(out.count() > 2 ? from : "FL+FR+FC+LFE+BL+BR+FLC+FRC+BC+SL+SR+TFL+TFR");
    constexpr int stride = 64;
    std::vector<double> matrix(stride * stride);
    // The levels mpv mixes at: libswresample's own, never turned down to make room.
    if (swr_build_matrix2(&all.layout, &out.layout, M_SQRT1_2, M_SQRT1_2, 0, 1000, 1, matrix.data(), stride,
                          AV_MATRIX_ENCODING_NONE, nullptr) < 0) return {};
    const auto level = [&](int o, int i) { return matrix[size_t(o * stride + i)]; };
    // mpv still fills an output speaker that the file lacks, so its sources stay in place.
    std::vector<bool> stays(size_t(all.count()));
    for (int o = 0; o < out.count(); ++o)
        for (int i = 0; i < all.count(); ++i)
            if (in.find(out.channel(o)) < 0 && level(o, i) != 0) stays[size_t(i)] = true;
    QByteArray channels;
    bool sums = false;
    for (int o = 0; o < out.count(); ++o) {
        if (in.find(out.channel(o)) < 0) continue;
        QByteArray terms;
        double total = 0;
        for (int i = 0; i < all.count(); ++i) {
            if (level(o, i) == 0) continue;
            // mpv would mix this one a second time.
            if (stays[size_t(i)]) return {};
            if (in.find(all.channel(i)) >= 0) total += std::abs(level(o, i));
            terms += (terms.isEmpty() ? "" : "+") + QByteArray::number(level(o, i), 'g', 17) + "*" + all.name(i);
        }
        if (!terms.isEmpty()) channels += "|" + out.name(o) + "=" + terms;
        sums |= total > 1.0001;
    }
    if (!sums) return {};
    for (int i = 0; i < all.count(); ++i)
        if (stays[size_t(i)]) channels += "|" + all.name(i) + "=" + all.name(i);
    return "pan=" + in.text + channels;
}

AudioEqualizer::Sound AudioEqualizer::preset(const QString &name) {
    if (name == "bass") return {{6, 3, 0, 0, 0}};
    if (name == "vocal" || name == "night") return {{-2, -2, 2, 4, 1}, name == "night"};
    return {};
}

QByteArray AudioEqualizer::property(const char *name) const {
    char *value = mpv_get_property_string(mpv, name);
    const QByteArray text(value);
    mpv_free(value);
    return text;
}

double AudioEqualizer::ceiling() const {
    const auto format = property("audio-out-params/format");
    // Integer output clips at full level before mpv applies the volume.
    if (!format.isEmpty() && !format.startsWith("float") && !format.startsWith("double")) return 1;
    return qBound(1., 1 / qMax(.001, volume), 8.);
}

bool AudioEqualizer::send(const char *filter, const char *option, const QByteArray &value) {
    const char *args[] = {"af-command", "equalizer", option, value.constData(), filter, nullptr};
    return mpv_command(mpv, args) >= 0;
}

bool AudioEqualizer::write() {
    const double limit = ceiling();
    // Double precision returns the original samples when every band is at zero.
    QByteArray chain = "@equalizer:lavfi=[aformat=sample_fmts=dblp,volume@gain=precision=double:volume=" +
                       QByteArray::number(level, 'f', 2) + "dB";
    const auto &levels = sound.levels;
    for (size_t i = 0; i < levels.size(); ++i)
        chain += ",equalizer@band" + QByteArray::number(int(i)) + "=f=" + QByteArray::number(centers[i]) +
                 ":t=o:w=2:g=" + QByteArray::number(levels[i]);
    // Night mode lifts quiet passages by 3 dB and compresses louder ones at 2:1
    // above -20 dB. Catch the onset of sudden effects before the makeup gain
    // boosts them, and link channels so the stereo image stays in place.
    if (sound.compress)
        chain += ",acompressor=threshold=0.1:ratio=2:attack=0.1:release=250:makeup=1.414:link=maximum";
    // mpv mixes channels the output lacks after these filters, which would add up to more
    // than the limiter let through. Mixing here leaves mpv nothing to add. The sound keeps
    // its channel layout, so an output that has the speakers can still take over.
    if (!mix.isEmpty()) chain += "," + mix;
    // alimiter can't limit above full level. Dividing by eight and multiplying back is exact.
    chain += ",alimiter@limiter=level_in=0.125:level_out=8:limit=" + QByteArray::number(limit / 8, 'f', 6) +
             ":level=0:attack=5:release=50:latency=1]";
    const char *args[] = {"af", "add", chain.constData(), nullptr};
    if (mpv_command(mpv, args) < 0) return false;
    written = sound;
    writtenMix = mix;
    applied = levels;
    appliedGain = writtenGain = level;
    appliedCeiling = writtenCeiling = limit;
    return installed = true;
}

bool AudioEqualizer::begin(bool hasAudio) {
    active = hasAudio;
    installed = false;
    mix.clear();
    if (!active) return false;
    const auto from = property("audio-params/channels"), to = property("audio-out-params/channels");
    // Most outputs are stereo. outputChanged() corrects this once mpv has opened it.
    mix = mixdown(from.isEmpty() ? property("current-tracks/audio/demux-channels") : from, to.isEmpty() ? "stereo" : to);
    return needed() && write();
}

bool AudioEqualizer::setGain(double dB, bool rewrite) {
    level = dB;
    if (!active) return true;
    if (!installed) return !needed() || write();
    if (level == appliedGain) return true;
    // A gain back at 0 dB keeps the filters until the next commit, where removing them can't be heard.
    if (send("volume@gain", "volume", QByteArray::number(level, 'f', 2) + "dB")) {
        appliedGain = level;
        return true;
    }
    return rewrite && write();
}

void AudioEqualizer::setSound(const Sound &value) {
    sound = value;
    if (!active) return;
    if (!installed) {
        if (needed()) write();
        return;
    }
    // Night mode and Vocal clarity share all five gains. Only replacing the
    // chain can add or remove the compressor.
    if (sound.compress != written.compress) {
        commit();
        return;
    }
    const auto &levels = sound.levels;
    for (size_t i = 0; i < levels.size(); ++i) {
        if (levels[i] == applied[i]) continue;
        // mpv refuses until new filters have received audio, as when a band moves quickly.
        if (!send(("equalizer@band" + QByteArray::number(int(i))).constData(), "g", QByteArray::number(levels[i]))) { write(); return; }
        applied[i] = levels[i];
    }
}

bool AudioEqualizer::setVolume(int percent) {
    // mpv's volume is cubic.
    volume = std::pow(percent / 100., 3);
    if (!installed) return false;
    const double limit = ceiling();
    if (limit == appliedCeiling) return false;
    if (send("alimiter@limiter", "limit", QByteArray::number(limit / 8, 'f', 6))) {
        appliedCeiling = limit;
        return false;
    }
    write();
    return true;
}

void AudioEqualizer::commit() {
    if (!installed) return;
    if (needed()) {
        if (stale()) write();
        return;
    }
    const char *args[] = {"af", "remove", "@equalizer", nullptr};
    installed = mpv_command(mpv, args) < 0;
}

void AudioEqualizer::outputChanged() {
    if (!active) return;
    const auto from = property("audio-params/channels"), to = property("audio-out-params/channels");
    if (!from.isEmpty() && !to.isEmpty()) mix = mixdown(from, to);
    // Real surround, or another track, can make the filters unnecessary. Any other
    // change here doesn't hide a removal.
    if (installed && writtenMix != mix) commit();
    else if (installed ? stale() : needed()) write();
}
