#pragma once
#include "FingerprintLibrary.h"

namespace EpisodeAudio {
// Whether two files hold the same episode, as another track, a copy or a dub, whatever they are called.
bool sameEpisode(const Print &a, const Print &b);

// Finds what one recording shares with others, using only fingerprints. The library must hold its show.
class Search {
public:
    // stopped ends the work between two steps.
    Search(Library &library, Print &subject, std::function<bool()> stopped);
    // Which episodes are still to be read. They count as not having a short segment until then, so one that
    // shows doesn't go away again.
    void expect(const QList<Episode> &episodes) { expected = episodes; }
    // Looks for the saved themes in the subject and in every other recording that wasn't checked.
    void recognize();
    // Looks for new themes that the subject shares with another recording. Each pair is compared once.
    void compare(const Print &other);
    // Compares it with the nearest episodes that are saved, and with more while the opening or ending is missing.
    void compareSaved();
    struct Found {
        Theme *theme = nullptr;
        int place = 0; // In the subject.
        Span span;     // It starts before the place where another theme has more of the segment.
        bool exact = false; // A near-perfect match, at least 28 seconds long.
    };
    // What can be skipped in the subject, in order.
    QList<Found> segments(bool brief) const;
    // Whether it has an opening and an ending.
    bool complete() const;
    // Whether another episode could still make an opening or ending longer, or show one.
    bool undecided() const;
private:
    // alike counts as one more episode that has it.
    bool accepted(const Theme &theme, const Member &member, const Place &place, const Print *alike = nullptr) const;
    const Print *alike(Span whole, const Theme &theme, const Found &piece) const;
    // The recording that stands for this one's episode: the subject, or else the first one that was asked about. Without
    // its fingerprints, only its name can tell, so then it's the recording itself.
    Recording counted(const Recording &recording) const;
    bool same(const Recording &a, const Recording &b) const { return counted(a).path == counted(b).path; }
    int episodes(const Theme &theme) const;
    bool established(const Theme &theme) const;
    void check(Theme &theme, const Print &print, bool sure);
    void stretched();
    const Member *subjectIn(const Theme &theme) const { return theme.member(subject.source); }
    Library &library;
    Print &subject;
    std::function<bool()> stopped;
    QList<Episode> expected;
    bool recognized = false;
    mutable QList<Print> distinct;     // One recording of each episode, for counted.
    mutable QHash<QString,int> which;  // Where the episode of each sound is in there.
    mutable QHash<QString,QList<Shared>> inCommon; // What two other episodes share around a place, for alike.
};
}
