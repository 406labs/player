#include "AudioEqualizer.h"
#include <mpv/client.h>

namespace {
constexpr int centers[] = {60, 250, 1000, 3500, 10000};
}

AudioEqualizer::Levels AudioEqualizer::preset(const QString &name) {
    if (name == "bass") return {6, 3, 0, 0, 0};
    if (name == "vocal") return {-2, -2, 2, 4, 1};
    return {};
}

QByteArray AudioEqualizer::filter() const {
    // Double precision returns the original samples when every band is at zero.
    QByteArray chain = "@equalizer:lavfi=[aformat=sample_fmts=dblp";
    for (size_t i = 0; i < levels.size(); ++i)
        chain += ",equalizer@band" + QByteArray::number(int(i)) + "=f=" + QByteArray::number(centers[i]) +
                 ":t=o:w=2:g=" + QByteArray::number(levels[i]);
    return chain + ",alimiter=limit=1:level=0:attack=5:release=50:latency=1]";
}

bool AudioEqualizer::write() {
    const auto chain = filter();
    const char *args[] = {"af", "add", chain.constData(), nullptr};
    if (mpv_command(mpv, args) < 0) return false;
    applied = written = levels;
    return installed = true;
}

bool AudioEqualizer::begin(bool audioOnly) {
    active = audioOnly;
    installed = false;
    if (!active || levels == Levels{}) return false;
    return write();
}

void AudioEqualizer::setLevels(const Levels &value) {
    levels = value;
    if (!active) return;
    if (!installed) {
        if (levels != Levels{}) write();
        return;
    }
    for (size_t i = 0; i < levels.size(); ++i) {
        if (levels[i] == applied[i]) continue;
        const auto band = "equalizer@band" + QByteArray::number(int(i)), gain = QByteArray::number(levels[i]);
        const char *args[] = {"af-command", "equalizer", "g", gain.constData(), band.constData(), nullptr};
        // mpv refuses until new filters have received audio, as when a band moves quickly.
        if (mpv_command(mpv, args) < 0) { write(); return; }
        applied[i] = levels[i];
    }
}

void AudioEqualizer::commit() {
    if (!installed) return;
    if (levels != Levels{}) { if (written != levels) write(); return; }
    const char *args[] = {"af", "remove", "@equalizer", nullptr};
    installed = mpv_command(mpv, args) < 0;
}
