#include "Crossfade.h"
#include <QDebug>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QVector>
#include <cmath>
#include <mpv/client.h>

#define CHECK(test, ...) do { if (!(test)) { qCritical() << __LINE__ << #test __VA_ARGS__; return 1; } } while (false)

namespace {
constexpr int rate = 48000;

bool ffmpeg(const QStringList &args) {
    return QProcess::execute("ffmpeg", QStringList{"-nostdin", "-v", "error", "-y"} + args) == 0;
}

// Plays part of a file through mpv with one fade and returns what reached the output.
QVector<float> play(const QString &file, const QString &output, double start, const QByteArray &filter, const AudioEqualizer::Levels &levels, int volume) {
    mpv_handle *mpv = mpv_create();
    for (const auto &[name, value] : {std::pair{"vo", "null"}, {"ao", "pcm"}, {"config", "no"}, {"audio-format", "float"}})
        mpv_set_option_string(mpv, name, value);
    const auto wav = output + ".wav";
    mpv_set_option_string(mpv, "ao-pcm-file", wav.toUtf8().constData());
    mpv_set_option_string(mpv, "volume", QByteArray::number(volume).constData());
    AudioEqualizer equalizer(mpv);
    equalizer.setVolume(volume);
    equalizer.setSound({levels});
    const auto path = file.toUtf8();
    const auto position = QByteArray::number(start);
    const char *load[] = {"loadfile", path.constData(), "replace", "-1", "pause=yes", nullptr};
    const char *add[] = {"af", "add", filter.constData(), nullptr};
    const char *seek[] = {"seek", position.constData(), "absolute+exact", nullptr};
    bool good = mpv_initialize(mpv) >= 0 && mpv_command(mpv, load) >= 0, sent = false, sought = false, cued = false;
    while (good) {
        const auto *event = mpv_wait_event(mpv, 20);
        if (event->event_id == MPV_EVENT_FILE_LOADED) {
            equalizer.begin(true);
            good = sent = mpv_command(mpv, add) >= 0 && mpv_command(mpv, seek) >= 0;
        }
        // Resume only once the seek is done. Sound buffered before it would otherwise reach
        // the output, from the wrong place and without the fade. The load's own restart
        // can come after the seek was sent, so wait for the seek to begin first.
        if (event->event_id == MPV_EVENT_SEEK && sent) sought = true;
        if (event->event_id == MPV_EVENT_PLAYBACK_RESTART && sought && !cued)
            good = cued = mpv_set_property_string(mpv, "pause", "no") >= 0;
        if (event->event_id == MPV_EVENT_NONE) good = false;
        if (event->event_id == MPV_EVENT_END_FILE) break;
    }
    mpv_terminate_destroy(mpv);
    QVector<float> samples;
    const auto raw = output + ".f32";
    QFile data(raw);
    if (!good || !ffmpeg({"-i", wav, "-f", "f32le", "-ac", "1", "-ar", QString::number(rate), raw}) || !data.open(QIODevice::ReadOnly)) return samples;
    samples.resize(data.size() / qsizetype(sizeof(float)));
    data.read(reinterpret_cast<char *>(samples.data()), samples.size() * qsizetype(sizeof(float)));
    return samples;
}
double power(const QVector<float> &samples, double at) {
    double sum = 0;
    for (int i = 0; i < rate / 10; ++i) sum += std::pow(samples.value(int(at * rate) + i), 2);
    return 10 * std::log10(qMax(1e-12, sum / (rate / 10)));
}
}

int main() {
    CHECK(Crossfade::length(5, 180, 200, 60) == 5);
    CHECK(Crossfade::length(12, 4, 4, 60) == 2);
    CHECK(Crossfade::length(12, 180, 8, 60) == 4 && Crossfade::length(12, 8, 180, 60) == 4);
    CHECK(Crossfade::length(6, 180, 180, 2) == 2 && Crossfade::length(6, 180, 180, .3) == 0);
    CHECK(Crossfade::length(0, 180, 180, 60) == 0 && Crossfade::length(5, 180, 0, 60) == 0 && Crossfade::length(5, 0, 180, 60) == 0);
    CHECK(!Crossfade::linear(80, {}) && !Crossfade::linear(89, {-3, 0, 0, 0, 0}) && Crossfade::linear(90, {}) && Crossfade::linear(40, {0, 0, 1, 0, 0}));

    QTemporaryDir directory;
    CHECK(directory.isValid());
    const auto file = [&](const char *name) { return directory.filePath(name); };
    // Different frequencies, so their powers add up as two songs' do.
    for (const auto &[name, frequency] : {std::pair{"ending.wav", 400}, {"starting.wav", 610}})
        CHECK(ffmpeg({"-f", "lavfi", "-i", QString("aevalsrc=0.98*sin(2*PI*%1*t):s=%2:d=6").arg(frequency).arg(rate), "-c:a", "pcm_s16le", file(name)}));

    // The last 3 s of one track against the first 3 s heard of the next, which resumes at 1 s.
    const auto blend = [&](int volume, const AudioEqualizer::Levels &levels) {
        const bool linear = Crossfade::linear(volume, levels);
        const auto out = play(file("ending.wav"), file("a"), 2, Crossfade::fadeOut(3, 3, linear), levels, volume);
        const auto in = play(file("starting.wav"), file("b"), 1, Crossfade::fadeIn(1, 3, linear), levels, volume);
        // A seek can round to the sample before.
        const bool complete = std::abs(out.size() - 4 * rate) < 5 && std::abs(in.size() - 5 * rate) < 5;
        QVector<float> sum(complete ? 6 * rate : 0);
        for (int i = 0; i < sum.size(); ++i) sum[i] = out.value(i) + (i < rate ? 0 : in.value(i - rate));
        return sum;
    };
    const auto peak = [](const QVector<float> &samples) {
        double most = 0;
        for (float value : samples) most = qMax(most, std::abs(double(value)));
        return most;
    };
    const auto even = blend(80, {});
    CHECK(!even.isEmpty());
    const double level = power(even, .5);
    for (double at = 1; at < 5; at += .25)
        CHECK(std::abs(power(even, at) - level) < .5, << "the blend keeps its loudness" << at << power(even, at) - level);
    const auto loud = blend(100, {}), boosted = blend(80, AudioEqualizer::preset("bass").levels);
    CHECK(peak(loud) > .9 && peak(loud) <= 1.0001, << peak(loud));
    CHECK(peak(boosted) > .5 && peak(boosted) <= 1.0001, << peak(boosted));
    // The sleep timer's fade leaves the sound before it untouched and ends in silence.
    const auto sleeping = play(file("ending.wav"), file("c"), 1, Crossfade::sleepOut(3, 2), {}, 100);
    CHECK(std::abs(sleeping.size() - 5 * rate) < 5, << sleeping.size());
    const double full = power(sleeping, .5);
    CHECK(std::abs(full - 10 * std::log10(.98 * .98 / 2)) < .2, << full);
    CHECK(std::abs(power(sleeping, 1.85) - full) < .1, << "before the fade" << power(sleeping, 1.85));
    CHECK(power(sleeping, 3) < full - 2, << "halfway" << power(sleeping, 3));
    CHECK(power(sleeping, 4.2) < -80, << "after the fade" << power(sleeping, 4.2));
    qInfo("Crossfade checks passed");
    return 0;
}
