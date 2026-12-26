#include "AudioEqualizer.h"
#include <QtMinMax>
#include <cmath>
#include <mpv/client.h>

namespace {
constexpr int centers[] = {60, 250, 1000, 3500, 10000};
}

AudioEqualizer::Sound AudioEqualizer::preset(const QString &name) {
    if (name == "bass") return {{6, 3, 0, 0, 0}};
    if (name == "vocal" || name == "night") return {{-2, -2, 2, 4, 1}, name == "night"};
    return {};
}

double AudioEqualizer::ceiling() const {
    char *value = mpv_get_property_string(mpv, "audio-out-params/format");
    const QByteArray format(value);
    mpv_free(value);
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
    // alimiter can't limit above full level. Dividing by eight and multiplying back is exact.
    chain += ",alimiter@limiter=level_in=0.125:level_out=8:limit=" + QByteArray::number(limit / 8, 'f', 6) +
             ":level=0:attack=5:release=50:latency=1]";
    const char *args[] = {"af", "add", chain.constData(), nullptr};
    if (mpv_command(mpv, args) < 0) return false;
    written = sound;
    applied = levels;
    appliedGain = writtenGain = level;
    appliedCeiling = writtenCeiling = limit;
    return installed = true;
}

bool AudioEqualizer::begin(bool hasAudio) {
    active = hasAudio;
    installed = false;
    if (!active || !needed()) return false;
    return write();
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
        if (!(written == sound) || writtenGain != level || writtenCeiling != ceiling()) write();
        return;
    }
    const char *args[] = {"af", "remove", "@equalizer", nullptr};
    installed = mpv_command(mpv, args) < 0;
}

void AudioEqualizer::outputChanged() {
    if (installed && (!(written == sound) || writtenGain != level || writtenCeiling != ceiling())) write();
}
