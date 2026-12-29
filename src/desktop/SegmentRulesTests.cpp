#include "SegmentRules.h"
#include <QFileInfo>
using namespace EpisodeAudio;

#define CHECK(x) do { if (!(x)) { qCritical("Failed at %d: %s",__LINE__,#x); return 1; } } while(false)

constexpr double hour = 2400;
constexpr Span cut{1200,1212}, scene{1200,1235}, opening{60,90};

static Vote vote(int season, int number, bool present, double bits = 1.5, double shift = .1, bool strong = false) {
    return {QString("/show/%1-%2.mkv").arg(season).arg(number),{"show",season,number},present,strong,bits,shift};
}
static bool shows(Span span, int season, int number, const QList<Vote> &votes) {
    return accepted("/show/this.mkv",{"show",season,number},kindOf(span,hour),length(span),votes);
}

static int names() {
    const auto known = [](const char *name, const QStringList &folder = {}) { return episodeOf(QString("/tv/")+name,folder); };
    CHECK((known("My.Show.S02E07.720p.mkv") == Episode{"my show",2,7}));
    CHECK((known("My Show - 07.mkv") == Episode{"my show",1,7}));
    // The same episode as it arrives, from two groups, and as it's named later.
    for (const char *name : {"[Group] My Show - 07 (1080p) [A1B2C3D4].mkv","[Other-Group][1080p] My_Show_-_07v2.mkv","My.Show.S01E07.mkv"})
        CHECK((known(name) == Episode{"my show",1,7}));
    for (const char *name : {"[Group] My Show S2 - 07 [1080p].mkv","My Show 2nd Season - 07.mkv","My Show Season 2 - 07.mkv"})
        CHECK((known(name) == Episode{"my show",2,7}));
    CHECK((known("S02E07.mkv") == Episode{"/tv",2,7}) && known("My Show S00E07.mkv").season == 0);
    CHECK((known("My Show 2x07.mkv") == known("my.show.s02e07.mp4")));
    // An article is often left out.
    CHECK((known("The My Show S01E07.mkv") == Episode{"my show",1,7}) && known("The S01E07.mkv").show == "the");
    CHECK(known("Theory S01E07.mkv").show == "theory" && known("Another S01E07.mkv").show == "another");
    CHECK(!known("Holiday.mkv").known() && known("Holiday.mkv").show == "/tv");

    // Numbers alone, with a gap in the middle.
    const QStringList anime{"924.mp4","925.mp4","926.mp4","995.mp4","996.mp4","997.mp4"};
    CHECK((known("925.mp4",anime) == Episode{"/tv",1,925}) && known("995.mp4",anime).known());
    // Films, and a film next to a numbered show.
    const QStringList films{"300.mkv","1917.mkv","2012.mkv"};
    for (const auto &film : films) CHECK(!episodeOf("/films/"+film,films).known());
    CHECK(!known("1917.mkv",anime+QStringList{"1917.mkv"}).known());
    CHECK(!known("1.mkv",{"1.mkv","2.mkv"}).known() && known("1.mkv",{"1.mkv","2.mkv","3.mkv"}).known());
    // Two files of one episode aren't two numbers.
    CHECK(!known("1.mkv",{"1.mkv","1.mp4","2.mkv"}).known());
    return 0;
}

static int briefSegments() {
    // At least two, and at least half, of the nearest episodes.
    CHECK(!shows(cut,1,5,{vote(1,4,true)}));
    CHECK(shows(cut,1,5,{vote(1,4,true),vote(1,6,true)}));
    CHECK(shows(cut,1,5,{vote(1,3,false),vote(1,4,true),vote(1,6,true),vote(1,7,false)}));
    CHECK(!shows(cut,1,5,{vote(1,2,false),vote(1,3,false),vote(1,4,true),vote(1,6,true),vote(1,7,false)}));
    // A match must be close and in the same place.
    CHECK(!shows(cut,1,5,{vote(1,4,true),vote(1,6,true,3.1)}));
    CHECK(!shows(cut,1,5,{vote(1,4,true),vote(1,6,true,1.5,.31)}));
    CHECK(shows(cut,1,5,{vote(1,4,true,3,.3),vote(1,6,true,3,.3)}));
    // Copies count once, and so does the episode itself.
    auto copy = vote(1,4,true);
    copy.path = "/show/dub.mkv";
    CHECK(!shows(cut,1,5,{vote(1,4,true),copy}));
    CHECK(!shows(cut,1,5,{vote(1,4,true),vote(1,5,true)}));
    // Other shows and files without a number don't count.
    auto other = vote(1,6,true), unnamed = other;
    other.episode.show = "another";
    unnamed.episode.number = -1;
    CHECK(!shows(cut,1,5,{vote(1,4,true),other,unnamed}));
    CHECK(!shows(cut,1,-1,{vote(1,4,true),vote(1,6,true)}));
    CHECK(!shows({1200,1209.9},1,5,{vote(1,4,true),vote(1,6,true)}));

    // Only the ten nearest count: a break that one season has keeps its button.
    QList<Vote> seasons;
    for (int i = 1; i <= 12; ++i) seasons << vote(1,i,false) << vote(2,i,true) << vote(3,i,false);
    CHECK(shows(cut,2,6,seasons) && !shows(cut,1,6,seasons));
    // Music that two far episodes share with this one.
    QList<Vote> music{vote(1,20,true),vote(1,21,true)};
    for (int i = 1; i <= 10; ++i) music << vote(1,i,false);
    CHECK(!shows(cut,1,5,music));

    // Only the newest episode is on disk. The earlier ones are known from their saved fingerprints.
    CHECK(!shows(cut,1,2,{vote(1,1,true)}) && shows(cut,1,3,{vote(1,1,true),vote(1,2,true)}));

    // The card changed inside a gap in the numbers. Episodes before it are too far away to vote.
    QList<Vote> gap{vote(0,995,true),vote(0,996,true),vote(0,998,false),vote(0,999,true)};
    for (int i = 930; i <= 945; ++i) gap << vote(0,i,false);
    CHECK(shows(cut,0,997,gap));
    CHECK(shows(cut,1,30,{vote(1,5,true),vote(1,6,true)}));
    CHECK(!shows(cut,1,31,{vote(1,5,true),vote(1,6,true)}));
    // A new season comes right after the last one, whatever its numbers are.
    CHECK(shows(cut,2,1,{vote(1,39,true),vote(1,40,true)}));
    return 0;
}

static int longSegments() {
    // One near-perfect match is enough for an intro or outro, never for a break.
    CHECK(shows(opening,1,5,{vote(1,4,true,1,.1,true)}) && !shows(opening,1,5,{vote(1,4,true,4)}));
    CHECK(shows({2300,2340},1,5,{vote(1,4,true,1,.1,true)}));
    CHECK(!shows(scene,1,5,{vote(1,4,true,1,.1,true)}) && shows(scene,1,5,{vote(1,4,true),vote(1,6,true,5)}));
    // The end of one episode, replayed at the start of the next.
    CHECK(!shows(opening,1,5,{vote(1,4,true,1,.9,true)}));
    // They need no episode number, only the same folder.
    const auto file = [](int i) { return Vote{QString("/show/%1.mkv").arg(i),{"/show"},true,false,4,.1}; };
    CHECK(accepted("/show/a.mkv",{"/show"},Kind::Intro,30,{file(1),file(2)}));
    CHECK(!accepted("/show/a.mkv",{"/show"},Kind::Intro,30,{file(1),file(1)}));

    CHECK(kindOf(opening,hour) == Kind::Intro && kindOf({600,612},hour) == Kind::Break);
    CHECK(kindOf({1799,1811},hour) == Kind::Break && kindOf({1800,1812},hour) == Kind::Outro);
    return 0;
}

static int edges() {
    // Both ends of a file count, by the same distance. In between, the picture decides.
    CHECK(fileEdge(0,hour) == 0. && fileEdge(2.4,hour) == 0. && !fileEdge(2.5,hour));
    CHECK(fileEdge(hour,hour) == hour && fileEdge(hour-2.4,hour) == hour && !fileEdge(hour-2.5,hour));
    // Two segments never overlap. A cut decides where one ends and the other starts, or else the end of the first one.
    const auto apart = [](Segment a, Segment b) {
        QList<Segment> two{a,b};
        separate(two);
        return two;
    };
    const Segment first{{100,110},Kind::Break}, second{{107,117},Kind::Break};
    const auto at = [](Segment s, bool start, bool end) { s.startCut = start; s.endCut = end; return s; };
    CHECK((apart(first,second) == QList<Segment>{first,{{110,117},Kind::Break}}));
    CHECK((apart(first,at(second,true,false)) == QList<Segment>{{{100,107},Kind::Break,false,true},at(second,true,false)}));
    for (const bool start : {false,true})
        CHECK((apart(at(first,false,true),at(second,start,true)) == QList<Segment>{at(first,false,true),{{110,117},Kind::Break,true,true}}));
    CHECK((apart(first,{{110,117},Kind::Break}) == QList<Segment>{first,{{110,117},Kind::Break}}));
    // Each one has the room up to its neighbors, even when their sound overlaps.
    const QList<Span> three{{40.05,64.94},{62.46,72.74},{100,130}};
    CHECK(roomFor(three,0).second == 62.46 && roomFor(three,0).first < 0 && (roomFor(three,1) == Span{64.94,100}));
    CHECK(roomFor(three,2).first == 72.74 && roomFor(three,2).second > hour && roomFor(QList<Span>{{5,20}},0).second > hour);
    return 0;
}

int main() { return names() || briefSegments() || longSegments() || edges(); }
