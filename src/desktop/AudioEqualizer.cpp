#include "AudioEqualizer.h"
#include <QtMinMax>
#include <cmath>
#include <mpv/client.h>
#include <optional>
#include <utility>
#include <vector>
extern "C" {
#include <libavutil/channel_layout.h>
#include <libswresample/swresample.h>
}

namespace {
constexpr int centers[] = {60, 250, 1000, 3500, 10000};

constexpr int block = 256;

// How long sound that has passed the limiter can take to play, in milliseconds. mpv buffers
// 200 ms, and the filters hold a little more, which lasts longer in slow playback.
int bufferedTime(double speed) { return 220 + qRound(50 / qBound(.1, speed, 1.)); }

// How much of Night mode is heard. A change takes half a second, one small step for each
// block of samples.
QByteArray nightLevel(bool on) {
    const auto to = QByteArray::number(int(on)), step = QByteArray::number(2 * block) + "/sample_rate";
    return "if(isnan(volume)," + to + ",volume+clip(" + to + "-volume,-" + step + "," + step + "))";
}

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
    // Integer output clips at full level before mpv applies the volume.
    if (!format.isEmpty() && !format.startsWith("float") && !format.startsWith("double")) return 1;
    return qBound(1., 1 / qMax(.001, volume), 8.);
}

bool AudioEqualizer::send(const char *filter, const char *option, const QByteArray &value) {
    const char *args[] = {"af-command", "equalizer", option, value.constData(), filter, nullptr};
    return mpv_command(mpv, args) >= 0;
}

bool AudioEqualizer::write(const Sound &start) {
    const double limit = ceiling();
    // Double precision returns the original samples when every band is at zero.
    QByteArray chain = "@equalizer:lavfi=[aformat=sample_fmts=dblp,volume@gain=precision=double:volume=" +
                       QByteArray::number(level, 'f', 2) + "dB";
    const auto &levels = start.levels;
    for (size_t i = 0; i < levels.size(); ++i)
        chain += ",equalizer@band" + QByteArray::number(int(i)) + "=f=" + QByteArray::number(centers[i]) +
                 ":t=o:w=2:g=" + QByteArray::number(levels[i]);
    // Night mode lifts quiet passages by 3 dB and compresses louder ones at 2:1
    // above -20 dB. Catch the onset of sudden effects before the makeup gain
    // boosts them, and link channels so the stereo image stays in place.
    // Replacing the filters is heard as a click, so the compressor always runs. What it
    // changes is added to the plain sound at a level that one command can move. At 0, the
    // plain sound stays exact. Small blocks keep its steps small in files with long ones.
    chain += ",asetnsamples=n=" + QByteArray::number(block) + ":p=0,asplit=3[plain][copy][wet];[copy]volume=precision=double:volume=-1[minus];[wet]"
             "acompressor=threshold=0.1:ratio=2:attack=0.1:release=250:makeup=1.414:link=maximum[night];"
             "[night][minus]amix=normalize=0,volume@night=eval=frame:precision=double:volume='" + nightLevel(start.compress) +
             "'[change];[plain][change]amix=normalize=0";
    // mpv mixes channels the output lacks after these filters, which would add up to more
    // than the limiter let through. Mixing here leaves mpv nothing to add. The sound keeps
    // its channel layout, so an output that has the speakers can still take over.
    if (!mix.isEmpty()) chain += "," + mix;
    // alimiter can't limit above full level. Dividing by eight and multiplying back is exact.
    chain += ",alimiter@limiter=level_in=0.125:level_out=8:limit=" + QByteArray::number(limit / 8, 'f', 6) +
             ":level=0:attack=5:release=50:latency=1" +
             // Tells settle() that sound has come through.
             ",ametadata=mode=add:key=playing:value=1]";
    const char *args[] = {"af", "add", chain.constData(), nullptr};
    if (mpv_command(mpv, args) < 0) return false;
    written = applied = start;
    pending = !(start == sound);
    writtenMix = mix;
    appliedGain = writtenGain = level;
    appliedCeiling = writtenCeiling = limit;
    return installed = true;
}

bool AudioEqualizer::begin(bool hasAudio) {
    // The sound of the last file is gone.
    raiseVolumeNow();
    active = hasAudio;
    installed = awaiting = false;
    mix.clear();
    if (!active) return false;
    format = property("audio-out-params/format");
    const auto from = property("audio-params/channels"), to = property("audio-out-params/channels");
    // Most outputs are stereo. outputChanged() corrects this once mpv has opened it.
    mix = mixdown(from.isEmpty() ? property("current-tracks/audio/demux-channels") : from, to.isEmpty() ? "stereo" : to);
    return needed() && write(sound);
}

bool AudioEqualizer::setGain(double dB, bool rewrite) {
    level = dB;
    if (!active) return true;
    if (!installed) return !needed() || write(sound);
    if (level == appliedGain) return true;
    // A gain back at 0 dB keeps the filters until the next commit, where removing them can't be heard.
    if (send("volume@gain", "volume", QByteArray::number(level, 'f', 2) + "dB")) {
        appliedGain = level;
        return true;
    }
    return rewrite && write(sound);
}

void AudioEqualizer::setSound(const Sound &value) {
    sound = value;
    if (!active) return;
    pending = true;
    if (installed) settle();
    // Filters that start at their final levels jump there. These begin without changing
    // the sound, and settle() moves them once they are playing.
    else if (needed()) write({});
}

void AudioEqualizer::settle() {
    if (awaiting && !layout.isEmpty()) {
        awaiting = false;
        mix = mixdown(layout, speakers);
        if (!mix.isEmpty()) write(sound);
    } else if (awaiting && !asked && (!asking.isValid() || asking.elapsed() >= 100)) {
        // The sound can start much later than the picture, so don't wait for the answer.
        asked = mpv_get_property_async(mpv, layoutReply, "audio-params/channels", MPV_FORMAT_STRING) >= 0;
        asking.start();
    }
    if (!installed || !pending) return;
    // A band moves without a jump only once it has heard some of the sound. Until then,
    // the next call tries again.
    if (property("af-metadata/equalizer/by-key/playing").isEmpty()) return;
    if (!setGain(level)) return;
    const double limit = ceiling();
    if (limit != appliedCeiling) {
        if (!send("alimiter@limiter", "limit", QByteArray::number(limit / 8, 'f', 6))) return;
        appliedCeiling = limit;
    }
    for (size_t i = 0; i < sound.levels.size(); ++i) {
        const int value = sound.levels[i];
        if (value == applied.levels[i]) continue;
        if (!send(("equalizer@band" + QByteArray::number(int(i))).constData(), "g", QByteArray::number(value))) return;
        applied.levels[i] = value;
    }
    if (sound.compress != applied.compress) {
        if (!send("volume@night", "volume", nightLevel(sound.compress))) return;
        applied.compress = sound.compress;
    }
    pending = false;
}

void AudioEqualizer::answered(const mpv_event &event) {
    asked = false;
    if (event.error >= 0) layout = *static_cast<char **>(static_cast<mpv_event_property *>(event.data)->data);
}

bool AudioEqualizer::setVolume(int percent, double speed) {
    // mpv's volume is cubic.
    volume = std::pow(percent / 100., 3);
    const double limit = ceiling();
    const bool lower = installed && limit < appliedCeiling;
    bool replaced = false;
    if (installed && limit != appliedCeiling) {
        if (send("alimiter@limiter", "limit", QByteArray::number(limit / 8, 'f', 6))) appliedCeiling = limit;
        else replaced = write(sound);
    }
    // Louder volumes that still wait are out of date. Earlier steps keep their own time, so
    // holding a key raises the volume steadily. A step back takes the time of the first one
    // it replaces, since the limit has been low enough from then on.
    std::optional<Rise> stale;
    while (!rises.empty() && rises.back().percent >= percent) {
        stale = rises.back();
        rises.pop_back();
    }
    if (percent > heard && stale) {
        stale->percent = percent;
        rises.push_back(*stale);
    } else if (percent > heard && (lower || !rises.empty())) {
        const int wait = bufferedTime(speed);
        rises.push_back({percent, wait, QDeadlineTimer(wait, Qt::PreciseTimer)});
    } else {
        rises.clear();
        sendVolume(percent);
    }
    return replaced;
}

void AudioEqualizer::sendVolume(int percent) {
    heard = percent;
    const auto value = QByteArray::number(percent);
    const char *args[] = {"set", "volume", value.constData(), nullptr};
    mpv_command_async(mpv, 0, args);
}

int AudioEqualizer::raiseVolume(bool paused) {
    if (rises.empty()) return -1;
    if (paused) {
        held = true;
        return -1;
    }
    if (std::exchange(held, false))
        for (auto &rise : rises) rise.due = QDeadlineTimer(rise.wait, Qt::PreciseTimer);
    while (!rises.empty() && rises.front().due.hasExpired()) {
        sendVolume(rises.front().percent);
        rises.erase(rises.begin());
    }
    return rises.empty() ? -1 : int(rises.front().due.remainingTime());
}

void AudioEqualizer::raiseVolumeNow() {
    if (!rises.empty()) sendVolume(rises.back().percent);
    rises.clear();
}

void AudioEqualizer::end() {
    active = installed = awaiting = false;
}

void AudioEqualizer::commit() {
    if (!installed) return;
    if (needed()) {
        if (uncommitted() || writtenMix != mix || writtenCeiling != ceiling()) write(sound);
        return;
    }
    const char *args[] = {"af", "remove", "@equalizer", nullptr};
    installed = mpv_command(mpv, args) < 0;
}

void AudioEqualizer::outputChanged() {
    if (!active) return;
    format = property("audio-out-params/format");
    const auto from = property("audio-params/channels"), to = property("audio-out-params/channels");
    if (!from.isEmpty() && !to.isEmpty()) mix = mixdown(from, to);
    // mpv sends this before it knows a new track's layout. If it then keeps the output open, it
    // never reports the layout, so settle() asks for it. A mix already in place can stay.
    awaiting = from.isEmpty() && !to.isEmpty() && mix.isEmpty();
    speakers = to;
    layout.clear();
    // Real surround, or another track, can make the filters unnecessary. Any other
    // change here doesn't hide a removal.
    if (installed && writtenMix != mix) commit();
    else if (installed) rebuilt();
    else if (needed()) write(sound);
}

void AudioEqualizer::rebuilt() {
    if (!installed) return;
    applied = written;
    appliedGain = writtenGain;
    appliedCeiling = writtenCeiling;
    pending = true;
    settle();
}
