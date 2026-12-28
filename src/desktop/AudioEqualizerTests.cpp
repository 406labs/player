#include "AudioEqualizer.h"
#include <QDebug>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QThread>
#include <QVector>
#include <cmath>
#include <functional>
#include <mpv/client.h>
#include <tuple>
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
    // Where the loudest sample is, in seconds.
    double peakTime() const {
        qsizetype loudest = 0;
        for (qsizetype i = 1; i < samples.size(); ++i) if (std::abs(samples[i]) > std::abs(samples[loudest])) loudest = i;
        return double(loudest) / rate;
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
    // Off plays the file as mpv does by itself.
    bool filtered = true;
    // Where each step ran. A busy machine can run one late.
    std::vector<double> at;
    // Runs all the time, for what happens between steps.
    std::function<void()> watch;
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
    // Stops the file one second after this volume is heard. The file has to be a long one: after
    // a delay it plays faster to catch up, so a short one could end before the volume rises.
    void stopAfter(double volume) {
        watch = [this, volume, end = -1.]() mutable {
            double now = 0;
            mpv_get_property(mpv, "volume", MPV_FORMAT_DOUBLE, &now);
            if (end < 0 && now == volume) end = position() + 1;
            if (end > 0 && position() >= end) command({"stop"});
        };
    }
    // Opens the file paused, as Player does, then runs each step at its position.
    bool play(const QString &file, const std::vector<std::pair<double, std::function<void()>>> &steps) {
        command({"loadfile", file.toUtf8().constData(), "replace", "-1", "pause=yes"});
        auto step = steps.begin();
        bool sought = false;
        QElapsedTimer timeout;
        timeout.start();
        while (!failed && timeout.elapsed() < 60000) {
            const auto *event = mpv_wait_event(mpv, .005);
            if (event->event_id == MPV_EVENT_FILE_LOADED) {
                // Player is slower to get here, and mpv has opened the output by then.
                for (bool open = false; !open && timeout.elapsed() < 10000;) {
                    char *format = mpv_get_property_string(mpv, "audio-out-params/format");
                    open = format;
                    mpv_free(format);
                    if (!open) QThread::msleep(5);
                }
                sought = false;
                if (equalizer.begin(filtered)) command({"seek", "0", "absolute+exact"});
                else mpv_set_property_string(mpv, "pause", "no");
            }
            // This output takes sound at once, so playing before the seek would leave the start in twice.
            if (event->event_id == MPV_EVENT_SEEK) sought = true;
            if (event->event_id == MPV_EVENT_PLAYBACK_RESTART && sought) mpv_set_property_string(mpv, "pause", "no");
            if (event->event_id == MPV_EVENT_PLAYBACK_RESTART) equalizer.rebuilt();
            if (event->event_id == MPV_EVENT_AUDIO_RECONFIG) equalizer.outputChanged();
            if (event->event_id == MPV_EVENT_GET_PROPERTY_REPLY) equalizer.answered(*event);
            equalizer.settle();
            equalizer.raiseVolume(false);
            if (watch) watch();
            if (event->event_id == MPV_EVENT_END_FILE) return step == steps.end();
            if (step != steps.end() && position() >= step->first) {
                at.push_back(position());
                (step++)->second();
            }
        }
        return false;
    }
};

// Mixes to one channel, or keeps every channel interleaved with 0.
Track decode(const QString &file, int channels = 1) {
    const auto raw = file + ".f32";
    Track track;
    if (!ffmpeg(QStringList{"-i", file, "-f", "f32le"} + (channels ? QStringList{"-ac", QString::number(channels)} : QStringList{}) + QStringList{"-ar", QString::number(rate), raw})) return track;
    QFile data(raw);
    if (!data.open(QIODevice::ReadOnly)) return track;
    track.samples.resize(data.size() / qsizetype(sizeof(float)));
    data.read(reinterpret_cast<char *>(track.samples.data()), track.samples.size() * qsizetype(sizeof(float)));
    return track;
}
bool within(double a, double b, double tolerance = .5) { return std::abs(a - b) <= tolerance; }
// Surround on fewer speakers, which mpv mixes after the equalizer's filters.
int surroundChecks() {
    QTemporaryDir directory;
    CHECK(directory.isValid());
    const auto file = [&](const char *name) { return directory.filePath(name); };
    CHECK(AudioEqualizer::mixdown("stereo", "stereo").isEmpty() && AudioEqualizer::mixdown("mono", "stereo").isEmpty());
    CHECK(AudioEqualizer::mixdown("5.1(side)", "5.1(side)").isEmpty() && AudioEqualizer::mixdown("5.1(side)", "5.1").isEmpty());
    CHECK(AudioEqualizer::mixdown("5.1", "7.1").isEmpty() && AudioEqualizer::mixdown("", "stereo").isEmpty() && AudioEqualizer::mixdown("unknown6", "stereo").isEmpty());
    CHECK(AudioEqualizer::mixdown("5.1", "5.1(alsa)").isEmpty() && !AudioEqualizer::mixdown("7.1", "5.1(alsa)").isEmpty());
    CHECK(AudioEqualizer::mixdown("5.1(side)", "stereo").startsWith("pan=5.1(side)|FL=1*FL+0.707"));
    // A different quiet sound in each channel, so a wrong or missing one shows.
    const auto surround = [&](const char *name, const char *layout, int channels, const char *level, bool same) {
        QStringList tones;
        for (int i = 0; i < channels; ++i) tones.append(QString("%1*sin(2*PI*%2*t)").arg(level).arg(same ? 110 : 110 + 97 * i));
        return ffmpeg({"-f", "lavfi", "-i", QString("aevalsrc='%1':s=%2:d=2:c='%3'").arg(tones.join('|')).arg(rate).arg(layout), "-c:a", "pcm_f32le", file(name)});
    };
    const auto property = [](mpv_handle *mpv, const char *name) {
        char *value = mpv_get_property_string(mpv, name);
        const QByteArray text(value);
        mpv_free(value);
        return text;
    };
    enum { none, limiting, mixing };
    const auto installed = [&](mpv_handle *mpv) {
        const auto text = property(mpv, "af");
        return !text.contains("@equalizer") ? none : text.contains("pan=") ? mixing : limiting;
    };
    for (const auto &[layout, channels, output] : {std::tuple{"5.1(side)", 6, "stereo"}, {"5.1", 6, "stereo"}, {"7.1", 8, "stereo"},
                                                   {"quad", 4, "stereo"}, {"7.1", 8, "5.1"}, {"5.1(side)", 6, "quad"}, {"5.1", 6, "mono"}}) {
        // Quiet sound comes out as mpv mixes it by itself, on every speaker.
        CHECK(surround("quiet.wav", layout, channels, "0.05", false));
        Track plain, mixed;
        for (const bool active : {false, true}) {
            Player player(file("mix-out.wav"), true);
            mpv_set_property_string(player.mpv, "audio-channels", output);
            mpv_set_property_string(player.mpv, "af", "@pace:lavfi=[arealtime=speed=4]");
            player.filtered = active;
            CHECK(player.play(file("quiet.wav"), {}));
            const int filters = installed(player.mpv);
            CHECK(filters == (active ? mixing : none), << layout << output << filters);
            (active ? mixed : plain) = decode(file("mix-out.wav"), 0);
        }
        CHECK(plain.samples.size() == mixed.samples.size() && plain.peak() > .05, << layout << output << plain.samples.size() << mixed.samples.size());
        Track difference;
        for (qsizetype i = 0; i < plain.samples.size(); ++i) difference.samples.append(plain.samples[i] - mixed.samples[i]);
        CHECK(difference.peak() < 1e-6, << layout << output << difference.peak());
    }
    {
        // The same loud sound in every channel adds up to 2.4 times full level.
        CHECK(surround("full.wav", "5.1(side)", 6, "0.97", true));
        const auto play = [&](const AudioEqualizer::Sound &sound, double gain, int volume, const char *output) {
            Player player(file("full-out.wav"), true, volume);
            mpv_set_property_string(player.mpv, "audio-channels", output);
            player.equalizer.setSound(sound);
            player.equalizer.setGain(gain);
            return player.play(file("full.wav"), {}) ? decode(file("full-out.wav"), 0) : Track{};
        };
        for (const auto &[name, gain, volume] : {std::tuple{"flat", 0., 100}, {"flat", 0., 80}, {"bass", 0., 65}, {"bass", 0., 100}, {"night", 10., 100}}) {
            const double peak = play(AudioEqualizer::preset(name), gain, volume, "stereo").peak();
            CHECK(peak <= 1.0001 && peak > .95, << name << gain << volume << peak);
        }
        // Real surround keeps every channel, without filters.
        CHECK(play({}, 0, 100, "5.1(side)").samples == decode(file("full.wav"), 0).samples);
    }
    {
        // Only the surround speakers have sound: at the sides in one track, at the back in the
        // other. Neither goes missing when the track changes, although the output stays the same.
        const auto rear = [&](const char *name, const char *layout, int frequency) {
            const auto tone = QString("0.3*sin(2*PI*%1*t)").arg(frequency);
            return ffmpeg({"-f", "lavfi", "-i", QString("aevalsrc='0*t|0*t|0*t|0*t|%1|%1':s=%2:d=4:c='%3'").arg(tone).arg(rate).arg(layout), "-c:a", "pcm_f32le", file(name)});
        };
        CHECK(rear("side.wav", "5.1(side)", 440) && rear("back.wav", "5.1", 880));
        CHECK(ffmpeg({"-i", file("side.wav"), "-i", file("back.wav"), "-map", "0:a", "-map", "1:a", "-c", "copy", file("rears.mov")}));
        Player player(file("rears-out.wav"), true);
        for (const auto &[name, value] : {std::pair{"audio-channels", "stereo"}, {"aid", "1"}}) mpv_set_property_string(player.mpv, name, value);
        CHECK(player.play(file("rears.mov"), {{1, [&] { player.equalizer.commit(); mpv_set_property_string(player.mpv, "aid", "2"); }}}));
        // Mixing the two equal channels to one brings back the 3 dB each lost in stereo.
        const auto result = decode(file("rears-out.wav"));
        const double end = double(result.samples.size()) / rate, expected = 20 * std::log10(.3);
        CHECK(within(result.tone(.3, 440), expected) && within(result.tone(end - .3, 880), expected), << result.tone(.3, 440) << result.tone(end - .3, 880) << expected);
    }
    {
        // The filters follow the output and the track while playing. The file outlasts these
        // checks, since mpv 0.41 can stop playing when a track changes in a short file that loops.
        CHECK(ffmpeg({"-stream_loop", "-1", "-i", file("full.wav"), "-f", "lavfi", "-i", "sine=r=48000,aformat=channel_layouts=stereo", "-map", "0:a", "-map", "1:a", "-c:a", "pcm_s16le", "-t", "60", file("tracks.mov")}));
        mpv_handle *mpv = mpv_create();
        for (const auto &[name, value] : {std::pair{"ao", "null"}, {"ao-null-channel-layouts", "stereo"}, {"aid", "1"}}) mpv_set_option_string(mpv, name, value);
        CHECK(mpv_initialize(mpv) >= 0);
        const auto path = file("tracks.mov").toUtf8();
        const char *load[] = {"loadfile", path.constData(), nullptr};
        CHECK(mpv_command(mpv, load) >= 0);
        AudioEqualizer equalizer(mpv);
        const auto next = [&](double seconds) {
            const auto *event = mpv_wait_event(mpv, seconds);
            const auto id = event->event_id;
            if (id == MPV_EVENT_FILE_LOADED) equalizer.begin(true);
            if (id == MPV_EVENT_AUDIO_RECONFIG) equalizer.outputChanged();
            if (id == MPV_EVENT_GET_PROPERTY_REPLY) equalizer.answered(*event);
            return id;
        };
        const auto settles = [&](const char *track, const char *speakers, std::initializer_list<int> filters) {
            QElapsedTimer wait;
            wait.start();
            while (wait.elapsed() < 10000) {
                const auto id = next(.05);
                equalizer.settle();
                if (id != MPV_EVENT_NONE || property(mpv, "audio-params/channels") != track || property(mpv, "audio-out-params/channels") != speakers) continue;
                for (const int expected : filters)
                    if (installed(mpv) == expected && equalizer.isInstalled() == (expected != none)) return true;
            }
            return false;
        };
        const auto output = [&](const char *layout) {
            const char *reload[] = {"ao-reload", nullptr};
            return mpv_set_property_string(mpv, "ao-null-channel-layouts", layout) >= 0 && mpv_command(mpv, reload) >= 0;
        };
        CHECK(settles("5.1(side)", "stereo", {mixing}));
        CHECK(output("5.1(side)") && settles("5.1(side)", "5.1(side)", {none}));
        CHECK(output("stereo") && settles("5.1(side)", "stereo", {mixing}));
        // The mix leaves stereo as it is, so it can stay.
        CHECK(mpv_set_property_string(mpv, "aid", "2") >= 0 && settles("stereo", "stereo", {none, mixing}));
        equalizer.setSound(AudioEqualizer::preset("bass"));
        CHECK(settles("stereo", "stereo", {limiting, mixing}));
        CHECK(mpv_set_property_string(mpv, "aid", "1") >= 0 && settles("5.1(side)", "stereo", {mixing}));
        // A quick switch to stereo and back, with the first event handled late. mpv keeps the
        // output open, and sends its last event before it knows that the track is surround again.
        for (const char *sound : {"bass", "night", "flat", "night", "flat", "bass"}) {
            equalizer.setSound(AudioEqualizer::preset(sound));
            CHECK(mpv_set_property_string(mpv, "aid", "2") >= 0);
            QElapsedTimer wait;
            for (wait.start(); property(mpv, "audio-params/channels") != "stereo"; QThread::msleep(1)) CHECK(wait.elapsed() < 10000);
            while (next(0) != MPV_EVENT_NONE) {}
            CHECK(installed(mpv) != mixing);
            CHECK(mpv_set_property_string(mpv, "aid", "1") >= 0);
            CHECK(settles("5.1(side)", "stereo", {mixing}), << sound);
        }
        CHECK(output("5.1(side)") && settles("5.1(side)", "5.1(side)", {limiting}));
        mpv_terminate_destroy(mpv);
    }
    qInfo("Surround sound checks passed");
    return 0;
}
}

int main(int argc, char **argv) {
    if (argc > 1 && QByteArray(argv[1]) == "surround") return surroundChecks();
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
        // Repeat a quiet and a loud passage. Switch off compression after the first
        // pair without changing the vocal EQ or the playback volume. The last pair
        // comes after the change has settled.
        const auto night = AudioEqualizer::preset("night"), vocal = AudioEqualizer::preset("vocal");
        CHECK(night.levels == vocal.levels && night.compress && !vocal.compress);
        CHECK(ffmpeg({"-f", "lavfi", "-i", QString("aevalsrc='if(lt(mod(t,3),1.5),0.02,0.5)*sin(2*PI*3500*t)':s=%1:d=9").arg(rate), "-c:a", "pcm_s16le", file("dialogue.wav")}));
        Player player(file("night.wav"), true);
        player.equalizer.setSound(night);
        CHECK(player.play(file("dialogue.wav"), {{3, [&] { player.equalizer.setSound(vocal); }}}));
        const auto result = decode(file("night.wav")), original = decode(file("dialogue.wav"));
        const double quiet = result.tone(1, 3500), loud = result.tone(2.6, 3500);
        const double normalQuiet = result.tone(7.2, 3500), normalLoud = result.tone(8.7, 3500);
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
        CHECK(ffmpeg({"-stream_loop", "1", "-i", file("two.wav"), "-c", "copy", file("twice.wav")}));
        CHECK(player.play(file("twice.wav"), {{1.5, [&] { before = output(); player.equalizer.setSound({{6, 0, 0, 0, 0}}); }},
                                              {6, [&] { after = output(); player.equalizer.setSound({{-6, 0, 0, 0, 0}}); }}}));
        const auto result = decode(file("live.wav"));
        CHECK(result.samples.size() == 2 * source.samples.size(), << result.samples.size() << source.samples.size());
        CHECK(!before.isEmpty() && before == after, << before << after);
        // Each change lands within a few seconds of its step.
        const double raised = player.at[1] - .1, lowered = 11.8;
        CHECK(player.at[1] - player.at[0] > .8 && player.at[1] < 8, << "steps ran too late to measure" << player.at[0] << player.at[1]);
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
        CHECK(ffmpeg({"-stream_loop", "9", "-i", file("master.wav"), "-c", "copy", file("long.wav")}));
        const auto master = decode(file("master.wav"));
        const double quieter = 60 * std::log10(.8);
        Player player(file("master-out.wav"), true, 80);
        player.equalizer.setSound(AudioEqualizer::preset("bass"));
        CHECK(player.play(file("long.wav"), {{3, [&] { player.equalizer.setVolume(100); player.stopAfter(100); }}}));
        const auto result = decode(file("master-out.wav"));
        CHECK(within(result.tone(2, 3500), master.tone(2, 3500) + quieter, .7), << "the boost turned the treble down"
              << result.tone(2, 3500) - master.tone(2, 3500) - quieter);
        CHECK(result.tone(2, 60) > master.tone(2, 60) + quieter + 5, << result.tone(2, 60) - master.tone(2, 60) - quieter);
        Track loud;
        loud.samples = result.samples.last(rate / 2);
        CHECK(result.peak() <= 1.0001 && loud.peak() > .95, << "full volume still limits. Peak" << result.peak() << "at" << result.peakTime()
              << "s, volume raised at" << player.at[0] << "s, peak at the end" << loud.peak());
    }
    {
        // mpv applies the volume to sound it has buffered, which passed the limiter before the
        // limit came down. This output normally takes sound at once, but while paused the buffer
        // fills, as it does all the time on a real device. A step back, as from a wheel turned
        // too far, still has to wait.
        for (const auto &steps : {std::vector<int>{100}, {100, 90}, {85, 90, 85}}) {
            Player player(file("resumed.wav"), true, 80);
            player.equalizer.setSound(AudioEqualizer::preset("bass"));
            CHECK(player.play(file("long.wav"), {{2, [&] {
                mpv_set_property_string(player.mpv, "pause", "yes");
                QThread::msleep(500);
                for (const int volume : steps) player.equalizer.setVolume(volume);
                // However long the pause is, the volume waits for the sound.
                for (int i = 0; i < 10; ++i) { player.equalizer.raiseVolume(true); QThread::msleep(50); }
                mpv_set_property_string(player.mpv, "pause", "no");
                player.stopAfter(steps.back());
            }}}));
            const auto result = decode(file("resumed.wav"));
            Track loud;
            loud.samples = result.samples.last(rate / 2);
            CHECK(result.peak() <= 1.0001 && loud.peak() > .95, << "raised while paused" << steps << "Peak" << result.peak() << "at" << result.peakTime()
                  << "s, peak at the end" << loud.peak());
        }
    }
    {
        // Only a volume that needs a lower limit waits, for as long as mpv's buffer lasts.
        Player player(file("steps.wav"), true, 80);
        player.equalizer.setSound(AudioEqualizer::preset("bass"));
        double buffer = 0, heard = 0;
        std::vector<std::pair<double, qint64>> changes;
        QElapsedTimer clock;
        clock.start();
        player.watch = [&] {
            // The volume is set in the background.
            mpv_wait_async_requests(player.mpv);
            double now = 0;
            mpv_get_property(player.mpv, "volume", MPV_FORMAT_DOUBLE, &now);
            if (now != heard) changes.push_back({heard = now, clock.elapsed()});
        };
        qint64 raised = 0;
        CHECK(player.play(file("long.wav"), {
            // Steps keep their order and wait, also when the last one goes back.
            {1, [&] {
                raised = clock.elapsed();
                player.equalizer.setVolume(85);
                player.equalizer.setVolume(100);
                QThread::msleep(50);
                player.equalizer.setVolume(90);
            }},
            {2.5, [&] {
                // A slow machine can get here before the steps above have been heard.
                while (player.equalizer.raiseVolume(false) >= 0) QThread::msleep(5);
                player.watch();
                player.equalizer.setVolume(60);
            }},
            // Turned down again before the louder volume was heard.
            {3.5, [&] { player.equalizer.setVolume(100); player.equalizer.setVolume(60); }},
            // Below 50% the limiter has nothing to lower.
            {5, [&] { player.equalizer.setVolume(30); player.equalizer.setVolume(45); }},
            {6, [&] { player.command({"stop"}); }}}));
        CHECK(mpv_get_property(player.mpv, "audio-buffer", MPV_FORMAT_DOUBLE, &buffer) >= 0 && buffer > 0);
        std::vector<double> volumes;
        for (const auto &[volume, time] : changes) {
            // Two changes at once can pass unseen in between.
            if (volume != 85 && volume != 30) volumes.push_back(volume);
            if (volume == 85 || volume == 90) CHECK(time - raised >= buffer * 1000, << "raised too soon" << volume << time - raised);
        }
        CHECK((volumes == std::vector<double>{80, 90, 60, 45}), << volumes);
    }
    {
        // Another file is opened while a louder volume waits. The last one is still playing.
        Player player(file("ended.wav"), true, 80);
        player.equalizer.setSound(AudioEqualizer::preset("bass"));
        double ended = 0, begun = 0;
        const auto heard = [&] {
            // The volume is set in the background.
            mpv_wait_async_requests(player.mpv);
            double now = 0;
            mpv_get_property(player.mpv, "volume", MPV_FORMAT_DOUBLE, &now);
            return now;
        };
        CHECK(player.play(file("master.wav"), {{1, [&] {
            player.equalizer.setVolume(100);
            player.equalizer.end();
            ended = heard();
            player.equalizer.begin(true);
            begun = heard();
        }}}));
        CHECK(ended == 80 && begun == 100, << "volume between two files" << ended << begun);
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
        // Every choice is reached without a break, starting with no filters. Two quick
        // changes come before those have received audio, and the last one counts.
        CHECK(ffmpeg({"-f", "lavfi", "-i", QString("aevalsrc='0.2*sin(2*PI*313*t)':s=%1:d=17").arg(rate), "-c:a", "pcm_s16le", file("steady.wav")}));
        CHECK(ffmpeg({"-i", file("steady.wav"), "-c:a", "flac", "-frame_size", "4096", file("steady.flac")}));
        const auto steady = decode(file("steady.wav"));
        Player player(file("switch.wav"), false);
        const auto choose = [&](const char *name) { return [&, name] { player.equalizer.setSound(AudioEqualizer::preset(name)); }; };
        CHECK(player.play(file("steady.flac"), {{.5, [&] { choose("bass")(); choose("vocal")(); }},
                                                {3.5, choose("night")}, {6.5, choose("vocal")}, {9.5, choose("night")}, {12.5, choose("flat")}}));
        const auto result = decode(file("switch.wav"));
        CHECK(player.at.back() < 13.5, << "steps ran too late to measure" << player.at.back());
        // Replaced filters lose the sound they hold, which shortens the file and breaks the wave.
        CHECK(result.samples.size() == steady.samples.size(), << result.samples.size() << steady.samples.size());
        CHECK(result.jump() < steady.jump() * 1.6, << result.jump() << steady.jump());
        // Bands move one after another, which adds up to 1 dB on the way. The plain and the
        // compressed sound at once would add 6 dB.
        CHECK(result.peak() < steady.peak() * 1.25, << result.peak() << steady.peak());
        const double before = steady.tone(1, 313), vocal = result.tone(player.at[1] - .1, 313), night = result.tone(player.at[2] - .1, 313);
        CHECK(vocal < before - 1 && vocal > before - 2, << vocal << before);
        // The tone is 6 dB above the threshold, so half of that comes off and 3 dB goes on.
        CHECK(night > vocal + .1 && night < vocal + 1, << night << vocal);
        // Flat again, the filters are still there and change nothing.
        CHECK(result.samples.mid(16 * rate) == steady.samples.mid(16 * rate));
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
        // A sound chosen after the filters started flat outlives a rebuild too.
        Player player(file("reload.wav"), false);
        bool uncommitted = false;
        CHECK(player.play(file("two.wav"), {{1, [&] { player.equalizer.setSound({{-6, 0, 0, 0, 0}}); }},
                                            {2, [&] { uncommitted = player.equalizer.uncommitted(); player.command({"ao-reload"}); }}}));
        const auto result = decode(file("reload.wav"));
        const double end = double(result.samples.size()) / rate;
        CHECK(uncommitted && end > 1 && within(result.tone(end - .5, 60), bass - 6), << end << result.tone(end - .5, 60) << bass);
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
        // A change in place waits for the paced filter, so the steps here land a third to half a second apart.
        CHECK(ffmpeg({"-f", "lavfi", "-i", QString("aevalsrc='0.1*sin(2*PI*60*t)+0.1*sin(2*PI*3500*t)':s=%1:d=18").arg(rate), "-c:a", "pcm_s16le", file("long.wav")}));
        CHECK(player.play(file("long.wav"), [&] {
            std::vector<std::pair<double, std::function<void()>>> steps;
            for (int i = 0; i < 20; ++i) steps.push_back({1.5 + i * .05, ramp});
            return steps;
        }()));
        const auto result = decode(file("ramp.wav"));
        CHECK(step == 20 && player.at.back() < 17, << "steps ran too late to measure" << player.at.back());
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
        // A seek from elsewhere returns the filters to their last written levels, so they are
        // moved again.
        Player player(file("other-seek.wav"), false);
        player.equalizer.setGain(-3);
        CHECK(player.play(file("seek.wav"), {{1, [&] { player.equalizer.setGain(-6); player.equalizer.setSound({{-6, 0, 0, 0, 0}}); }},
                                             {3, [&] { player.command({"seek", "1", "absolute+exact"}); }}}));
        const auto result = decode(file("other-seek.wav")), original = decode(file("seek.wav"));
        const double end = double(result.samples.size()) / rate;
        const double moved = result.tone(end - .15, 80) - original.tone(5, 80);
        CHECK(within(result.tone(.5, 60), original.tone(1, 60) - 3) && moved < -10 && moved > -13, << moved);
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
        // A new sound moves the filters that are there. The next commit writes it.
        const auto placed = filters();
        const auto night = [&](int level) { return filters().contains("volume='if(isnan(volume)," + QByteArray::number(level) + ",volume+clip(" + QByteArray::number(level) + "-volume,-512/sample_rate,512/sample_rate))'[change]"); };
        equalizer.setSound(AudioEqualizer::preset("night"));
        CHECK(filters() == placed && night(0) && equalizer.uncommitted(), << filters());
        equalizer.commit();
        CHECK(filters().contains("volume=4.00dB") && night(1) && !equalizer.uncommitted(), << filters());
        equalizer.setSound({{3, 0, 0, 0, 0}});
        equalizer.commit();
        CHECK(filters().contains("volume=4.00dB") && filters().contains("w=2:g=3") && night(0), << filters());
        equalizer.setSound({});
        // The gain stays in place until the next seek.
        for (int attempt = 0; attempt < 50 && !equalizer.setGain(0); ++attempt) mpv_wait_event(mpv, .05);
        CHECK(equalizer.gain() == 0 && equalizer.uncommitted() && !filters().isEmpty(), << filters());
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
