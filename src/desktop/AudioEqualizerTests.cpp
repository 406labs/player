#include "AudioEqualizer.h"
#include <QDebug>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QVector>
#include <cmath>
#include <functional>
#include <mpv/client.h>
#include <vector>

#define CHECK(test, ...) do { if (!(test)) { qCritical() << __LINE__ << #test __VA_ARGS__; return 1; } } while (false)

namespace {
constexpr int rate = 48000;

struct Track {
    QVector<float> samples;
    // Level of one frequency in dB, over a tenth of a second.
    double tone(double at, double frequency) const {
        const int from = int(at * rate), count = rate / 10;
        if (from < 0 || from + count > samples.size()) return -999;
        double a = 0, b = 0;
        for (int i = 0; i < count; ++i) {
            const double phase = 2 * M_PI * frequency * i / rate;
            a += samples[from + i] * std::cos(phase);
            b += samples[from + i] * std::sin(phase);
        }
        return 20 * std::log10(qMax(1e-9, 2 * std::hypot(a, b) / count));
    }
    double jump() const {
        double most = 0;
        for (qsizetype i = 1; i < samples.size(); ++i) most = qMax(most, std::abs(double(samples[i]) - samples[i - 1]));
        return most;
    }
    double peak() const {
        double most = 0;
        for (float value : samples) most = qMax(most, std::abs(double(value)));
        return most;
    }
};

bool ffmpeg(const QStringList &args) {
    return QProcess::execute("ffmpeg", QStringList{"-nostdin", "-v", "error", "-y"} + args) == 0;
}

// Plays a file through mpv at a steady pace and returns what reached the output.
struct Player {
    mpv_handle *mpv = mpv_create();
    AudioEqualizer equalizer{mpv};
    const QString path;
    bool failed = false;
    // Where each step ran. A busy machine can run one late.
    std::vector<double> at;
    Player(const QString &path, bool floating, int volume = 100) : path(path) {
        for (const auto &[name, value] : {std::pair{"vo", "null"}, {"vid", "no"}, {"ao", "pcm"}, {"config", "no"}, {"af", "@pace:lavfi=[arealtime=speed=1.5]"}})
            mpv_set_option_string(mpv, name, value);
        mpv_set_option_string(mpv, "ao-pcm-file", path.toUtf8().constData());
        if (floating) mpv_set_option_string(mpv, "audio-format", "float");
        mpv_set_option_string(mpv, "volume", QByteArray::number(volume).constData());
        equalizer.setVolume(volume);
        failed = mpv_initialize(mpv) < 0;
    }
    ~Player() { mpv_terminate_destroy(mpv); }
    double position() const {
        double value = -1;
        mpv_get_property(mpv, "time-pos", MPV_FORMAT_DOUBLE, &value);
        return value;
    }
    void command(std::initializer_list<const char *> list) {
        std::vector<const char *> args(list);
        args.push_back(nullptr);
        if (mpv_command(mpv, args.data()) < 0) { qCritical() << "mpv refused" << args[0]; failed = true; }
    }
    // Opens the file paused, as Player does, then runs each step at its position.
    bool play(const QString &file, const std::vector<std::pair<double, std::function<void()>>> &steps) {
        command({"loadfile", file.toUtf8().constData(), "replace", "-1", "pause=yes"});
        auto step = steps.begin();
        QElapsedTimer timeout;
        timeout.start();
        while (!failed && timeout.elapsed() < 60000) {
            const auto *event = mpv_wait_event(mpv, .005);
            if (event->event_id == MPV_EVENT_FILE_LOADED) {
                if (equalizer.begin(true)) command({"seek", "0", "absolute+exact"});
                mpv_set_property_string(mpv, "pause", "no");
            }
            if (event->event_id == MPV_EVENT_AUDIO_RECONFIG) equalizer.outputChanged();
            if (event->event_id == MPV_EVENT_END_FILE) return step == steps.end();
            if (step != steps.end() && position() >= step->first) {
                at.push_back(position());
                (step++)->second();
            }
        }
        return false;
    }
};

Track decode(const QString &file) {
    const auto raw = file + ".f32";
    Track track;
    if (!ffmpeg({"-i", file, "-f", "f32le", "-ac", "1", "-ar", QString::number(rate), raw})) return track;
    QFile data(raw);
    if (!data.open(QIODevice::ReadOnly)) return track;
    track.samples.resize(data.size() / qsizetype(sizeof(float)));
    data.read(reinterpret_cast<char *>(track.samples.data()), track.samples.size() * qsizetype(sizeof(float)));
    return track;
}
bool within(double a, double b, double tolerance = .5) { return std::abs(a - b) <= tolerance; }
}

int main() {
    QTemporaryDir directory;
    CHECK(directory.isValid());
    const auto file = [&](const char *name) { return directory.filePath(name); };
    const auto generate = [&](const char *expression, const char *name) {
        return ffmpeg({"-f", "lavfi", "-i", QString("aevalsrc=%1:s=%2:d=6").arg(expression).arg(rate), "-c:a", "pcm_s16le", file(name)});
    };
    CHECK(generate("'0.1*sin(2*PI*60*t)+0.1*sin(2*PI*3500*t)'", "two.wav"));
    CHECK(generate("'0.98*sin(2*PI*60*t)'", "loud.wav"));
    // The tone after 4 s differs, so a check there can't read audio from before the seek.
    CHECK(generate("'0.1*if(lt(t,4),sin(2*PI*60*t),sin(2*PI*80*t))'", "seek.wav"));
    // Noise exposes rounding that a steady tone can hide.
    CHECK(ffmpeg({"-f", "lavfi", "-i", "anoisesrc=d=6:c=pink:a=0.5:seed=3:r=" + QString::number(rate), "-c:a", "pcm_s16le", file("noise.wav")}));
    const auto source = decode(file("two.wav"));
    const double bass = source.tone(1, 60), presence = source.tone(1, 3500);

    CHECK(AudioEqualizer::preset("unknown").flat());
    {
        // Repeat a quiet and a loud passage. Switch off compression halfway
        // through without changing the vocal EQ or the playback volume.
        const auto night = AudioEqualizer::preset("night"), vocal = AudioEqualizer::preset("vocal");
        CHECK(night.levels == vocal.levels && night.compress && !vocal.compress);
        CHECK(generate("'if(lt(mod(t,3),1.5),0.02,0.5)*sin(2*PI*3500*t)'", "dialogue.wav"));
        Player player(file("night.wav"), true);
        player.equalizer.setSound(night);
        CHECK(player.play(file("dialogue.wav"), {{3, [&] { player.equalizer.setSound(vocal); }}}));
        const auto result = decode(file("night.wav")), original = decode(file("dialogue.wav"));
        const double quiet = result.tone(1, 3500), loud = result.tone(2.6, 3500);
        const double normalQuiet = result.tone(4.2, 3500), normalLoud = result.tone(5.7, 3500);
        CHECK(within(normalQuiet - original.tone(1, 3500), normalLoud - original.tone(2.6, 3500)));
        CHECK(normalQuiet > original.tone(1, 3500) + 3);
        CHECK(within(quiet - normalQuiet, 3) && loud < normalLoud - 3, << quiet << normalQuiet << loud << normalLoud);
        // The first instant of the loud passage must be softer too.
        const Track compressed{result.samples.mid(0, 3 * rate)};
        CHECK(compressed.peak() < original.peak(), << compressed.peak() << original.peak());
    }
    {
        Player player(file("live.wav"), false);
        QByteArray before, after;
        const auto output = [&] {
            char *value = mpv_get_property_string(player.mpv, "audio-out-params");
            const QByteArray text(value);
            mpv_free(value);
            return text;
        };
        // Starts flat with no filters, adds Bass boost, then changes one band.
        CHECK(player.play(file("two.wav"), {{1.5, [&] { before = output(); player.equalizer.setSound({{6, 0, 0, 0, 0}}); }},
                                            {3, [&] { after = output(); player.equalizer.setSound({{-6, 0, 0, 0, 0}}); }}}));
        const auto result = decode(file("live.wav"));
        CHECK(result.samples.size() == source.samples.size(), << result.samples.size() << source.samples.size());
        CHECK(!before.isEmpty() && before == after, << before << after);
        // Each change lands between its step and about half a second later.
        const double raised = player.at[1] - .1, lowered = 5.8;
        CHECK(player.at[1] - player.at[0] > .8 && player.at[1] < 4.8, << "steps ran too late to measure" << player.at[0] << player.at[1]);
        CHECK(within(result.tone(1, 60), bass) && within(result.tone(raised, 60), bass + 6) && within(result.tone(lowered, 60), bass - 6),
              << result.tone(1, 60) << result.tone(raised, 60) << result.tone(lowered, 60) << bass);
        CHECK(within(result.tone(raised, 3500), presence) && within(result.tone(lowered, 3500), presence));
        CHECK(result.jump() < source.jump() * 1.6, << result.jump() << source.jump());
    }
    {
        Player player(file("flat.wav"), false);
        CHECK(player.play(file("two.wav"), {}));
        CHECK(decode(file("flat.wav")).samples == source.samples);
    }
    {
        Player player(file("return.wav"), false);
        player.equalizer.setSound(AudioEqualizer::preset("bass"));
        CHECK(player.play(file("noise.wav"), {{1.5, [&] { player.equalizer.setSound({}); }}}));
        const auto result = decode(file("return.wav")), noise = decode(file("noise.wav"));
        CHECK(result.samples.size() == noise.samples.size(), << result.samples.size());
        // The filters settle once the bands return to zero, and then change nothing.
        CHECK(result.samples.mid(4 * rate) == noise.samples.mid(4 * rate));
    }
    {
        Player player(file("loud-out.wav"), true);
        player.equalizer.setSound({{12, 0, 0, 0, 0}});
        CHECK(player.play(file("loud.wav"), {}));
        const double peak = decode(file("loud-out.wav")).peak();
        CHECK(peak <= 1.0001 && peak > .89, << peak);
    }
    {
        // Modern masters stay near full level, with bass and treble at once. Below full
        // volume a boost has to raise its own band and leave the others where they were.
        CHECK(generate("'clip(0.75*sin(2*PI*60*t)+0.23*sin(2*PI*3500*t),-1,1)'", "master.wav"));
        const auto master = decode(file("master.wav"));
        const double quieter = 60 * std::log10(.8);
        Player player(file("master-out.wav"), true, 80);
        player.equalizer.setSound(AudioEqualizer::preset("bass"));
        CHECK(player.play(file("master.wav"), {{3, [&] {
            player.equalizer.setVolume(100);
            mpv_set_property_string(player.mpv, "volume", "100");
        }}}));
        const auto result = decode(file("master-out.wav"));
        CHECK(within(result.tone(2, 3500), master.tone(2, 3500) + quieter, .7), << "the boost turned the treble down"
              << result.tone(2, 3500) - master.tone(2, 3500) - quieter);
        CHECK(result.tone(2, 60) > master.tone(2, 60) + quieter + 5, << result.tone(2, 60) - master.tone(2, 60) - quieter);
        Track loud;
        loud.samples = result.samples.mid(5 * rate);
        CHECK(result.peak() <= 1.3 && loud.peak() <= 1.0001, << "full volume still limits" << loud.peak());
    }
    {
        Player player(file("seek-out.wav"), false);
        player.equalizer.setSound({{3, 0, 0, 0, 0}});
        CHECK(player.play(file("seek.wav"), {{1, [&] { player.equalizer.setSound({{-12, 0, 0, 0, 0}}); }},
                                             {2, [&] { player.equalizer.commit(); player.command({"seek", "4.5", "absolute+exact"}); }}}));
        const auto result = decode(file("seek-out.wav")), original = decode(file("seek.wav"));
        const double end = double(result.samples.size()) / rate;
        CHECK(within(result.tone(0, 60), original.tone(0, 60) + 3, 1), << "equalized from the first sample" << result.tone(0, 60));
        // The last 1.5 s follow the seek.
        CHECK(within(result.tone(end - 1.4, 80) - original.tone(5, 80), result.tone(end - .3, 80) - original.tone(5, 80)) &&
              result.tone(end - 1.4, 80) < original.tone(5, 80) - 9, << result.tone(end - 1.4, 80) << original.tone(5, 80));
    }
    {
        // mpv refuses a level change until new filters have received audio. That takes
        // a moment, so try until one change comes too soon and has to be written instead.
        mpv_handle *mpv = mpv_create();
        mpv_set_option_string(mpv, "ao", "null");
        CHECK(mpv_initialize(mpv) >= 0);
        const auto two = file("two.wav").toUtf8();
        const char *load[] = {"loadfile", two.constData(), "replace", "-1", "pause=yes", nullptr};
        CHECK(mpv_command(mpv, load) >= 0);
        QElapsedTimer opening;
        opening.start();
        while (mpv_wait_event(mpv, .1)->event_id != MPV_EVENT_PLAYBACK_RESTART) CHECK(opening.elapsed() < 20000);
        bool written = false;
        for (int attempt = 0; attempt < 50 && !written; ++attempt) {
            const char *remove[] = {"af", "set", "", nullptr};
            CHECK(mpv_command(mpv, remove) >= 0);
            AudioEqualizer equalizer(mpv);
            equalizer.begin(true);
            equalizer.setSound({{2, 0, 0, 0, 0}});
            equalizer.setSound({{4, 0, 0, 0, 0}});
            char *filters = mpv_get_property_string(mpv, "af");
            written = QByteArray(filters).contains("f=60:t=o:w=2:g=4");
            mpv_free(filters);
            mpv_wait_event(mpv, .05);
        }
        mpv_terminate_destroy(mpv);
        CHECK(written);
    }
    {
        // pcm starts a new file when reloaded, so this one holds only what follows.
        Player player(file("reload.wav"), false);
        player.equalizer.setSound({{3, 0, 0, 0, 0}});
        CHECK(player.play(file("two.wav"), {{1, [&] { player.equalizer.setSound({{-6, 0, 0, 0, 0}}); }},
                                            {2, [&] { player.command({"ao-reload"}); }}}));
        const auto result = decode(file("reload.wav"));
        const double end = double(result.samples.size()) / rate;
        CHECK(end > 1 && within(result.tone(end - .5, 60), bass - 6), << end << result.tone(end - .5, 60) << bass);
    }
    {
        // A gain alone installs the filters and moves every frequency together.
        Player raised(file("gain-up.wav"), true);
        raised.equalizer.setGain(6);
        CHECK(raised.play(file("two.wav"), {}));
        const auto up = decode(file("gain-up.wav"));
        CHECK(within(up.tone(1, 60), bass + 6) && within(up.tone(1, 3500), presence + 6), << up.tone(1, 60) << up.tone(1, 3500));
        Player lowered(file("gain-down.wav"), true);
        lowered.equalizer.setGain(-10);
        CHECK(lowered.play(file("two.wav"), {}));
        const auto down = decode(file("gain-down.wav"));
        CHECK(within(down.tone(1, 60), bass - 10) && within(down.tone(1, 3500), presence - 10), << down.tone(1, 60));
    }
    {
        // A quiet episode raised by the full boost, with Night mode at full volume, still can't clip.
        CHECK(generate("'if(lt(mod(t,2),1),0.02,0.5)*sin(2*PI*1000*t)'", "explosion.wav"));
        Player player(file("explosion-out.wav"), true);
        player.equalizer.setSound(AudioEqualizer::preset("night"));
        player.equalizer.setGain(10);
        CHECK(player.play(file("explosion.wav"), {}));
        const double peak = decode(file("explosion-out.wav")).peak();
        CHECK(peak <= 1.0001 && peak > .5, << peak);
    }
    {
        // Twenty steps of half a decibel, as a measurement arriving mid-file does, starting with no filters.
        // A step mpv refuses waits for the next one, and the last one writes the filters if it has to.
        Player player(file("ramp.wav"), false);
        int step = 0;
        const auto ramp = [&] {
            ++step;
            player.equalizer.setGain(step * .5, step == 20);
        };
        // A change in place waits for the paced filter, so the steps here land about a third of a second apart.
        CHECK(ffmpeg({"-f", "lavfi", "-i", QString("aevalsrc='0.1*sin(2*PI*60*t)+0.1*sin(2*PI*3500*t)':s=%1:d=12").arg(rate), "-c:a", "pcm_s16le", file("long.wav")}));
        CHECK(player.play(file("long.wav"), [&] {
            std::vector<std::pair<double, std::function<void()>>> steps;
            for (int i = 0; i < 20; ++i) steps.push_back({1.5 + i * .05, ramp});
            return steps;
        }()));
        const auto result = decode(file("ramp.wav"));
        CHECK(step == 20 && player.at.back() < 11, << "steps ran too late to measure" << player.at.back());
        const double last = player.at.back() + .5;
        CHECK(within(result.tone(.5, 60), bass) && within(result.tone(last, 60), bass + 10) && within(result.tone(last, 3500), presence + 10),
              << result.tone(.5, 60) << result.tone(last, 60) << bass << player.at.back());
        // Each step can move the wave by no more than the louder tone itself does, with the same margin as a band change.
        CHECK(result.jump() < source.jump() * std::pow(10, .5) * 1.6, << result.jump() << source.jump());
    }
    {
        // A gain changed in place survives a seek Player sends, which commits first.
        Player player(file("gain-seek.wav"), false);
        player.equalizer.setGain(-3);
        CHECK(player.play(file("seek.wav"), {{1, [&] { player.equalizer.setGain(-12, true); }},
                                             {2, [&] { player.equalizer.commit(); player.command({"seek", "4.5", "absolute+exact"}); }}}));
        const auto result = decode(file("gain-seek.wav")), original = decode(file("seek.wav"));
        const double end = double(result.samples.size()) / rate;
        CHECK(within(result.tone(0, 60), original.tone(0, 60) - 3, 1), << result.tone(0, 60));
        CHECK(within(result.tone(end - .5, 80), original.tone(5, 80) - 12), << result.tone(end - .5, 80) << original.tone(5, 80));
    }
    {
        // A gain back at 0 dB keeps the filters until a commit removes them. A new sound keeps the gain.
        mpv_handle *mpv = mpv_create();
        mpv_set_option_string(mpv, "ao", "null");
        CHECK(mpv_initialize(mpv) >= 0);
        const auto two = file("two.wav").toUtf8();
        const char *load[] = {"loadfile", two.constData(), "replace", "-1", nullptr};
        CHECK(mpv_command(mpv, load) >= 0);
        QElapsedTimer opening;
        opening.start();
        while (mpv_wait_event(mpv, .1)->event_id != MPV_EVENT_PLAYBACK_RESTART) CHECK(opening.elapsed() < 20000);
        const auto filters = [&] {
            char *value = mpv_get_property_string(mpv, "af");
            const QByteArray text(value);
            mpv_free(value);
            return text;
        };
        AudioEqualizer equalizer(mpv);
        CHECK(!equalizer.begin(true) && filters().isEmpty());
        equalizer.setGain(4);
        CHECK(filters().contains("volume@gain=precision=double:volume=4.00dB"), << filters());
        equalizer.setSound(AudioEqualizer::preset("night"));
        CHECK(filters().contains("volume=4.00dB") && filters().contains("acompressor"), << filters());
        equalizer.setSound({{3, 0, 0, 0, 0}});
        CHECK(filters().contains("volume=4.00dB") && !filters().contains("acompressor"), << filters());
        equalizer.setSound({});
        // The gain stays in place until the next seek.
        for (int attempt = 0; attempt < 50 && !equalizer.setGain(0); ++attempt) mpv_wait_event(mpv, .05);
        CHECK(equalizer.gain() == 0 && equalizer.gainPending() && !filters().isEmpty(), << filters());
        equalizer.commit();
        CHECK(filters().isEmpty() && !equalizer.isInstalled(), << filters());
        mpv_terminate_destroy(mpv);
    }
    {
        // mpv's own A-B loop rebuilds the filters at their last written values before Player hears of
        // the seek. A gain changed during the first pass has to be written then, or the start of the
        // first repeat plays at the old gain for as long as mpv buffered.
        Player player(file("loop-out.wav"), false);
        CHECK(mpv_set_property_string(player.mpv, "ab-loop-a", "0.5") >= 0 && mpv_set_property_string(player.mpv, "ab-loop-b", "3.5") >= 0 &&
              mpv_set_property_string(player.mpv, "ab-loop-count", "1") >= 0);
        player.equalizer.setGain(-1);
        CHECK(player.play(file("two.wav"), {{1, [&] {
            player.equalizer.setGain(-18);
            player.equalizer.commit();
        }}}));
        const auto result = decode(file("loop-out.wav"));
        // 3.5 s of the first pass, then the repeat from 0.5 s.
        CHECK(within(result.tone(.3, 60), bass - 1) && within(result.tone(3, 60), bass - 18), << result.tone(.3, 60) << result.tone(3, 60));
        for (double at : {3.55, 3.8, 4.2})
            CHECK(within(result.tone(at, 60), bass - 18), << "the repeat starts at the old gain" << at << result.tone(at, 60) << bass);
    }
    qInfo("Equalizer sound checks passed");
    return 0;
}
