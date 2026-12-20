#pragma once

#include <QByteArray>
#include <QString>
#include <array>

struct mpv_handle;

// Five bands and a limiter inside mpv, for audio-only files. Levels change while
// a track plays, because replacing the filters drops a few milliseconds of sound.
class AudioEqualizer {
public:
    // Bass, low mids, mids, presence and treble, in dB.
    using Levels = std::array<int, 5>;
    static Levels preset(const QString &name);

    explicit AudioEqualizer(mpv_handle *mpv) : mpv(mpv) {}
    void setLevels(const Levels &value);
    // mpv turns the sound down after these filters. Below full volume, that leaves
    // room for a boost, so the limiter doesn't have to turn the whole track down.
    // True when the filters had to be replaced, which drops the audio mpv buffered.
    bool setVolume(int percent);
    // Call for each file once its tracks are known. True means that audio mpv
    // buffered before this call lacks the equalizer.
    bool begin(bool audioOnly);
    void end() { active = installed = false; }
    // mpv rebuilds its filters on a seek or a track change, and then returns to the
    // levels last written. Write the current ones first, or remove flat filters.
    void commit();
    // A new output device resets the levels too, but doesn't hide a removal.
    void outputChanged();

private:
    bool write();
    bool send(const char *filter, const char *option, const QByteArray &value);
    double ceiling() const;
    mpv_handle *const mpv;
    Levels levels{}, applied{}, written{};
    double volume = 1, appliedCeiling = 1, writtenCeiling = 1;
    bool active = false, installed = false;
};
