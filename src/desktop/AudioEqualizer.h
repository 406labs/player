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
    // Call for each file once its tracks are known. True means that audio mpv
    // buffered before this call lacks the equalizer.
    bool begin(bool audioOnly);
    void end() { active = installed = false; }
    // mpv rebuilds its filters on a seek or a track change, and then returns to the
    // levels last written. Write the current ones first, or remove flat filters.
    void commit();
    // A new output device resets the levels too, but doesn't hide a removal.
    void outputChanged() { if (installed && written != levels) write(); }

private:
    bool write();
    QByteArray filter() const;
    mpv_handle *const mpv;
    Levels levels{}, applied{}, written{};
    bool active = false, installed = false;
};
