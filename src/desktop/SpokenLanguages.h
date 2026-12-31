#pragma once
#include "TranscriptionCues.h"
#include <vector>

// Finds the parts of a video where people speak another language. A wrong switch is worse than a
// missed one, so anything unclear stays in the main language. Languages are numbers here, and all
// times are in milliseconds.
namespace SpokenLanguages {
using TranscriptionCues::Segments;

// How likely each language is, by its number.
using Chances = std::vector<float>;
struct Piece {
    int start, end;
    // Empty as long as nobody has listened.
    Chances heard = {};
};
using Pieces = QList<Piece>;
struct Part { int start, end, language; };
using Parts = QList<Part>;

// Cuts 16 kHz sound at its quietest moments.
struct Size { int shortest, longest; };
// Long enough to be sure of a language nobody has heard yet.
constexpr Size careful{3000, 7000};
// Short enough to keep up with a conversation, once the languages are known.
constexpr Size fine{1500, 3500};
Pieces cut(const std::vector<float> &audio, Size size);
// The windows that sound the most like another language. Music does too, so there's a limit.
QList<int> doubtful(const Pieces &windows, int main);
// The other languages that are really spoken: neighboring pieces are sure of them. A model names a
// language even in silence, so it has to be surer than that.
QList<int> accepted(const Pieces &pieces, int main, const Chances &silence);
// Whether a piece can be in one of these languages, or in one that nobody has found yet. Where every
// window it's in is sure that it can't, listening again would only take time.
bool possible(const Piece &piece, const Pieces &windows, int main, const QList<int> &languages);
// Which language is spoken when. The first one is the main language, and also what a piece is in when
// nobody has listened to it.
Parts follow(const Pieces &pieces, const QList<int> &languages, const Chances &silence);
// The words that were said in this time. A line that goes beyond it is cut between two words.
Segments clip(const Segments &lines, int start, int end);

// Whisper always listens to 30 seconds. Short parts in one language share that time, with a pause
// between them.
QList<Parts> batches(const Parts &parts, int language);
std::vector<float> join(const std::vector<float> &audio, const Parts &batch);
// Puts what was heard in a batch back to where it was said.
Segments restore(const Segments &lines, const Parts &batch);
}
