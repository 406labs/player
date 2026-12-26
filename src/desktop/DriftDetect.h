#pragma once
#include <QByteArray>
#include <QList>
#include <optional>

// Finds the speed and offset that place subtitle lines over speech in the
// whole audio track. Single frames of speech detection are unreliable, but
// hundreds of lines agree only at the right timing. Broadcast captures are
// also often edited a little differently around recaps and ad breaks, so
// the lines are then matched to speech onsets, adding a jump wherever
// enough of them move together.
namespace DriftDetect {
constexpr int sampleRate = 8000, frameSamples = 200;
constexpr double frameSeconds = double(frameSamples) / sampleRate;
constexpr double minRate = .9, maxRate = 1.1;

// Subtitle times, plus any shift from a line onward that stays in place.
struct Cue { double start, end, shift = 0; };
// A line the user lined up. The fit passes through it.
struct Pin { double cueStart, videoTime, shift = 0; };
enum class Outcome { Found, Unclear };
// From this line onward (in subtitle time), move lines by this much more.
struct Jump { double cueStart, delta; };
struct Result {
    Outcome outcome = Outcome::Unclear;
    // The offset puts line starts where speech starts. Many subtitles appear a
    // little before anyone speaks but still leave when the speech ends, so an
    // offset up to leadIn smaller, which puts line ends where speech ends,
    // fits the audio just as well.
    double rate = 1, offset = 0, leadIn = 0;
    QList<Jump> jumps;
    double score = 0, runnerUp = 0;
};

// Mean power per 25 ms frame of band-limited 16-bit PCM, fed in pieces. Its two channels are
// the mono sum and what it cancels out, and each frame comes from the louder one.
class Energy {
public:
    void feed(const QByteArray &pcm);
    QList<float> decibels() const { return frames; }
private:
    QByteArray rest;
    QList<float> frames;
};

// How far each frame rises above the quiet floor around it, centred so
// that lines placed at random score zero.
QList<float> speech(const QList<float> &decibels);
Result detect(const QList<float> &speech, const QList<Cue> &cues, std::optional<Pin> pin = {});

// Where to move lines that now sit at offset `from`, moving each stretch
// between jumps no further than needed: anywhere up to the lead-in ahead of
// the speech still fits it, so lines that already lead their words stay put.
struct Placement { double offset; QList<Jump> jumps; };
Placement settle(const Result &result, double from);
}
