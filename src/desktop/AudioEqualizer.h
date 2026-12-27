#pragma once

#include <QByteArray>
#include <QDeadlineTimer>
#include <QElapsedTimer>
#include <QString>
#include <array>
#include <vector>

struct mpv_handle;
struct mpv_event;

// A gain, five bands, a compressor and a limiter inside mpv. Levels change while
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
    // Moves filters already playing to the new sound without a break. New ones start flat
    // and move once they have received audio, so call settle() until then. It also mixes a
    // new track whose layout mpv didn't know in time for outputChanged().
    void setSound(const Sound &value);
    void settle();
    // Pass on each reply to a property request with this number.
    static constexpr uint64_t layoutReply = 13;
    void answered(const mpv_event &event);
    // The sound the filters are set to now, which mpv's list of filters doesn't show.
    Sound playing() const { return installed ? applied : Sound{}; }
    double playingGain() const { return installed ? appliedGain : 0; }
    // A fixed gain in dB ahead of the bands, so Night mode and the limiter see the
    // corrected level. False when mpv refused to change it in place; commit() writes it
    // then, as does a later call with rewrite set.
    bool setGain(double dB, bool rewrite = false);
    double gain() const { return level; }
    bool isInstalled() const { return installed; }
    // A change made in place is lost when mpv rebuilds the filters on its own, as on a
    // seek Player didn't send, until rebuilt() makes it again. commit() writes it.
    bool uncommitted() const { return installed && (writtenGain != level || !(written == sound)); }
    // mpv turns the sound down after these filters. Below full volume, that leaves
    // room for a boost, so the limiter doesn't have to turn the whole track down.
    // Sets mpv's volume too. Sound that mpv has buffered already passed the limiter, so a
    // volume that needs a lower limit waits until that sound has played. Call raiseVolume()
    // until then. True when the filters had to be replaced, which drops the audio mpv buffered.
    bool setVolume(int percent, double speed = 1);
    // Sends the volumes that have waited long enough. Returns the milliseconds until the next
    // one, or -1 for none. Buffered sound stays while paused, so call this again on resuming.
    int raiseVolume(bool paused);
    // For when no buffered sound can be heard at full level.
    void raiseVolumeNow();
    // Call for each file once its tracks are known. True means that audio mpv
    // buffered before this call lacks the equalizer.
    bool begin(bool hasAudio);
    // The file can still be heard until the next one opens, so a louder volume keeps waiting.
    void end();
    // mpv rebuilds its filters on a seek or a track change, and then returns to the
    // levels last written. Write the current ones first, or remove flat filters.
    void commit();
    // Call when mpv may have rebuilt its filters without a commit, as on a seek Player didn't
    // send. Moves them from what was last written to the current levels. Writing them again
    // could come after mpv has read the end of the file, and new filters never hear of that.
    void rebuilt();
    // A new output device resets the levels too, and it or a new track can change whether
    // the channels are mixed.
    void outputChanged();
    // The output's sample format, for a change that outputChanged() isn't told about.
    void setFormat(const QByteArray &value) { format = value; }
    // The filter that mixes a layout down for an output as mpv would. Empty if no output
    // channel gets more than one full channel. Both are mpv's names, such as "5.1(side)".
    static QByteArray mixdown(const QByteArray &from, const QByteArray &to);

private:
    // Replaces the filters. They start at this sound.
    bool write(const Sound &start);
    bool needed() const { return !sound.flat() || level != 0 || !mix.isEmpty(); }
    QByteArray property(const char *name) const;
    bool send(const char *filter, const char *option, const QByteArray &value);
    double ceiling() const;
    void sendVolume(int percent);
    mpv_handle *const mpv;
    // What was chosen, what the filters return to when mpv rebuilds them, and how they play now.
    Sound sound, written, applied;
    QByteArray mix, writtenMix;
    // The speakers, and the layout of a track that mpv didn't know in time, once it answers.
    QByteArray speakers, layout;
    QElapsedTimer asking;
    // Every seek needs this, and reading it from mpv then could wait for a picture.
    QByteArray format;
    // Volumes waiting for the buffered sound, each louder than the one before.
    struct Rise { int percent, wait; QDeadlineTimer due; };
    std::vector<Rise> rises;
    // What mpv plays at, in percent, and whether playback paused while a volume waited.
    int heard = 100;
    bool held = false;
    double volume = 1, appliedCeiling = 1, writtenCeiling = 1;
    double level = 0, appliedGain = 0, writtenGain = 0;
    bool active = false, installed = false, pending = false, awaiting = false, asked = false;
};
