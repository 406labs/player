#pragma once

#include <QByteArray>
#include <QString>
#include <array>

struct mpv_handle;

// A gain, five bands and a limiter inside mpv. Levels change while
// a track plays, because replacing the filters drops a few milliseconds of sound.
// Surround on fewer speakers uses the limiter with no bands set too, since the
// channels add up to more than full level.
class AudioEqualizer {
public:
    // Bass, low mids, mids, presence and treble, in dB.
    using Levels = std::array<int, 5>;
    struct Sound {
        Levels levels{};
        bool compress = false;

        bool flat() const { return !compress && levels == Levels{}; }
        bool operator==(const Sound &other) const { return compress == other.compress && levels == other.levels; }
    };
    static Sound preset(const QString &name);

    explicit AudioEqualizer(mpv_handle *mpv) : mpv(mpv) {}
    void setSound(const Sound &value);
    // A fixed gain in dB ahead of the bands, so Night mode and the limiter see the
    // corrected level. False when mpv refused to change it in place; commit() writes it
    // then, as does a later call with rewrite set.
    bool setGain(double dB, bool rewrite = false);
    double gain() const { return level; }
    bool isInstalled() const { return installed; }
    // A gain changed in place is lost when mpv rebuilds the filters on its own, as on a
    // seek Player didn't send. commit() then writes it again.
    bool gainPending() const { return installed && writtenGain != level; }
    // mpv turns the sound down after these filters. Below full volume, that leaves
    // room for a boost, so the limiter doesn't have to turn the whole track down.
    // True when the filters had to be replaced, which drops the audio mpv buffered.
    bool setVolume(int percent);
    // Call for each file once its tracks are known. True means that audio mpv
    // buffered before this call lacks the equalizer.
    bool begin(bool hasAudio);
    void end() { active = installed = false; }
    // mpv rebuilds its filters on a seek or a track change, and then returns to the
    // levels last written. Write the current ones first, or remove flat filters.
    void commit();
    // A new output device resets the levels too, and it or a new track can change whether
    // the channels are mixed.
    void outputChanged();
    // The filter that mixes a layout down for an output as mpv would. Empty if no output
    // channel gets more than one full channel. Both are mpv's names, such as "5.1(side)".
    static QByteArray mixdown(const QByteArray &from, const QByteArray &to);

private:
    bool write();
    bool needed() const { return !sound.flat() || level != 0 || !mix.isEmpty(); }
    bool stale() const { return !(written == sound) || writtenGain != level || writtenMix != mix || writtenCeiling != ceiling(); }
    QByteArray property(const char *name) const;
    bool send(const char *filter, const char *option, const QByteArray &value);
    double ceiling() const;
    mpv_handle *const mpv;
    Sound sound, written;
    QByteArray mix, writtenMix;
    Levels applied{};
    double volume = 1, appliedCeiling = 1, writtenCeiling = 1;
    double level = 0, appliedGain = 0, writtenGain = 0;
    bool active = false, installed = false;
};
