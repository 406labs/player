#include "MediaProcess.h"
#include "SegmentSearch.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <cmath>
#include <tuple>
using namespace EpisodeAudio;

#define CHECK(x) do { if (!(x)) { qCritical("Failed at %d: %s",__LINE__,#x); return 1; } } while(false)

static Span longest(const QList<Segment> &segments, Kind kind) {
    Span span;
    for (const auto &s : segments) if (s.kind == kind && s.span.second-s.span.first > span.second-span.first) span = s.span;
    return span;
}
static Span openingOf(const QList<Segment> &segments) { return longest(segments,Kind::Intro); }
static Span endingOf(const QList<Segment> &segments) { return longest(segments,Kind::Outro); }

// Changing chords with deterministic but independent surrounding material.
static QByteArray music(int seconds, quint32 seed) {
    QRandomGenerator rng(seed);
    QByteArray audio;
    for (int part=0; part<seconds*3; ++part) {
        double hz[3];
        for (double &f : hz) f = 110*std::pow(2.,rng.bounded(36)/12.);
        for (int i=0; i<3675; ++i) {
            double sample = 0;
            for (auto f : hz) sample += 8000*std::sin(i*f*6.283185307/11025);
            qint16 value = qint16(sample);
            audio.append(reinterpret_cast<const char *>(&value),2);
        }
    }
    return audio;
}

// Each episode has its opening and ending 13 seconds later than the one before. The ending is in the last quarter.
constexpr int seconds = 400, opens = 6, ends = 301;
static bool write(const QString &path, const QByteArray &bytes) {
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return false;
    QDataStream wave(&file);
    wave.setByteOrder(QDataStream::LittleEndian);
    wave.writeRawData("RIFF",4);
    wave << quint32(36+bytes.size());
    wave.writeRawData("WAVEfmt ",8);
    wave << quint32(16) << quint16(1) << quint16(1) << quint32(11025) << quint32(22050) << quint16(2) << quint16(16);
    wave.writeRawData("data",4);
    wave << quint32(bytes.size());
    return file.write(bytes)==bytes.size();
}
static bool episode(const QString &path, int index) {
    auto bytes = music(seconds,index+1);
    const auto intro = music(32,1234), outro = music(48,4567);
    // 13 seconds is exactly 105 hops, exercising the near-identical pair rule.
    bytes.replace((opens+index*13)*22050,intro.size(),intro);
    bytes.replace((ends+index*13)*22050,outro.size(),outro);
    return write(path,bytes);
}

// What counts as the same recording, with words that change slowly, as those of real sound do.
static int recordings() {
    QRandomGenerator random(21);
    Words song{random.generate()};
    while (song.size()<260) song << (song.last() ^ (1u<<random.bounded(32)));
    const auto file=[&](const Words &piece) {
        Words words;
        for (int i=0; i<100; ++i) words << random.generate();
        words += piece;
        for (int i=0; i<200; ++i) words << random.generate();
        return Part{words,0,true};
    };
    const auto same=[&](const Words &piece, bool expected, const Words &original) {
        const auto a=file(original), b=file(piece);
        const auto one=shared(a,1e6,b,1e6,longEnough), two=shared(b,1e6,a,1e6,longEnough);
        return one.size()==1 && two.size()==1 && one[0].strong==expected && two[0].strong==expected;
    };
    CHECK(same(song,true,song));
    // Half a second of something else is fine, a second isn't.
    auto spoken=song;
    for (int i=100; i<104; ++i) spoken[i] ^= 0xff;
    CHECK(same(spoken,true,song));
    for (int i=104; i<108; ++i) spoken[i] ^= 0xff;
    CHECK(same(spoken,false,song));
    // These words jump back and forth, so each word of the song fits between two of them. They don't fit the song.
    auto jumping=song;
    for (int i=0; i<jumping.size(); ++i) jumping[i] ^= i%2 ? 0x1f : 0x3e0;
    CHECK(same(jumping,false,song));
    // A few long notes are too little to recognize a recording by.
    Words notes;
    for (int i=0; i<260; ++i) notes << song[i/3];
    CHECK(same(notes,false,notes));
    // Without a number, a file is the same episode as its other tracks and its copies, also from another encoder. With one,
    // it's the same as its dubs too.
    const auto print=[](const QString &path, const Words &words) {
        Print print{{},{{words,0,true}},true,{}};
        print.source.path=path;
        print.source.episode=episodeOf(path,{});
        print.source.hash=soundOf(print.parts);
        return print;
    };
    const auto words=file(song).words, others=file(song).words;
    auto encoded=words;
    for (auto &word : encoded) word ^= 1u<<random.bounded(32);
    const auto film=print("/films/One.mkv",words);
    CHECK(sameEpisode(film,print("/films/Copy.mkv",words)) && sameEpisode(film,print("/films/Copy.mkv",encoded)));
    CHECK(sameEpisode(film,print("/films/One.mkv",others)) && !sameEpisode(film,print("/films/Two.mkv",others)));
    const auto first=print("/shows/Show S01E01.mkv",words);
    CHECK(sameEpisode(first,print("/shows/Show S01E01 - dub.mkv",others)) && !sameEpisode(first,print("/shows/Show S01E02.mkv",others)));
    return 0;
}

// Two files rarely start within the same step of the fingerprint. Whether they hold the same song must not depend
// on that, nor on which of them is open.
static int positions() {
    const auto fingerprint=[](const QByteArray &sound) {
        Fingerprinter printer;
        printer.feed(sound);
        return Part{printer.finish(),0,true};
    };
    const auto song=music(40,1234), other=music(40,99);
    const auto a=fingerprint(music(40,1)+song+music(40,2));
    // The second file has another sound over the song: a little, as after another encoder, or a lot.
    for (const double loudness : {0.,.1,.3}) {
        auto mixed=song;
        auto *samples=reinterpret_cast<qint16 *>(mixed.data());
        const auto *over=reinterpret_cast<const qint16 *>(other.constData());
        for (int i=0; i<mixed.size()/2; ++i) samples[i]=qint16(samples[i]*(1-loudness)+over[i]*loudness);
        const auto whole=music(50,3)+mixed+music(40,4);
        for (int start=0; start<1365; start+=105) {
            const auto b=fingerprint(whole.mid(start*2));
            const auto one=shared(a,1e6,b,1e6,longEnough), two=shared(b,1e6,a,1e6,longEnough);
            CHECK(one.size()==1 && two.size()==1 && qAbs(one[0].a.first-40)<2 && qAbs(one[0].a.second-80)<2);
            CHECK(one[0].strong==(loudness<.2) && two[0].strong==one[0].strong);
        }
    }
    return 0;
}

// Once QProcess has run on a Mac, Qt handles the end of every program on the main thread. This test
// fingerprints there too, and an M4 can't run that handler in the middle of Apple's FFT.
static int execute(const QString &program, const QStringList &arguments) {
    MediaProcess process;
    process.start(program,arguments);
    return process.waitForFinished(60000) && process.exitStatus()==QProcess::NormalExit ? process.exitCode() : -1;
}

static int matching() {
    QRandomGenerator random(19);
    // Unless a test says otherwise, both files go on long after their last word.
    const auto same=[](const Words &a, const Words &b, double aEnd=1e6, double bEnd=1e6) {
        return shared({a,0,true},aEnd,{b,0,true},bEnd,longEnough);
    };
    const auto at=[](int word) { return word*step+midpoint; };
    Words a,b;
    for (int i=0; i<1100; ++i) { a << random.generate(); b << random.generate(); }
    for (int i=80; i<330; ++i) b[i+96] = a[i];
    b[79+96] = ~a[79];
    b[330+96] = ~a[330];
    auto m = same(a,b);
    CHECK(m.size()==1 && m[0].strong && m[0].bits==0 && qAbs(m[0].a.first-at(80))<1e-8 && qAbs(m[0].a.second-at(330))<1e-8 &&
          qAbs(m[0].b.first-at(176))<1e-8 && qAbs(m[0].b.second-at(426))<1e-8);
    CHECK(shared({a,0,true},1e6,{b,0,true},1e6,32).isEmpty());
    CHECK(sameRecording(a,a) && !sameRecording(a,b));
    CHECK(same(Words(700,0),Words(700,0)).isEmpty());
    const auto known = m[0].b;
    auto noisy = a;
    for (int i=80; i<330; ++i) noisy[i] ^= (i%13==0 ? 1023u : 31u);
    CHECK(agrees(confirmed(noisy,b,known),m[0].a));
    for (int i=80; i<120; ++i) noisy[i] = random.generate();
    CHECK(!confirmed(noisy,b,known).second);
    // What reaches the edge of a part that was cut from a file may go on outside it, unless that part is a theme.
    const Part piece{b.mid(172,260),100,false};
    CHECK(shared({a,0,true},1e6,piece,1e6,longEnough).isEmpty());
    const auto inTheme = shared({a,0,true},1e6,piece,1e6,longEnough,true);
    CHECK(inTheme.size()==1 && qAbs(inTheme[0].a.first-at(80))<1e-8 && qAbs(inTheme[0].b.first-100-at(4))<1e-8);
    for (int i=80; i<330; ++i) a[i+460]=a[i];
    CHECK(same(a,b).size()==2 && !confirmed(a,b,known).second);
    // Remove the repeated phrase before constructing a unique credit sequence.
    for (int i=80; i<330; ++i) a[i+460]=random.generate();
    for (int i=0; i<1100; ++i) b[i] = i<780 ? random.generate() : a[i];
    const double end = a.size()*step+2*midpoint;
    // Whether the end of the first file, and of the second, is where the segment ends.
    const auto endsAt=[](const QList<Shared> &found, double x, double y) {
        return found.size()==1 && qAbs(found[0].a.second-x)<1e-8 && qAbs(found[0].b.second-y)<1e-8;
    };
    CHECK(endsAt(same(a,b),at(1100),at(1100)) && endsAt(same(a,b,end,end+10),at(1100),at(1100)));
    CHECK(endsAt(same(a,b,end,end),end,end));
    // A short match cannot justify extending a fade to the end of the file.
    CHECK(endsAt(same(a.mid(0,1070),b,end-30*step,end),at(1070),at(1070)));
    CHECK(endsAt(same(a.mid(0,1040),b,end-60*step,end),at(1040),at(1040)));
    for (int i=400; i<780; ++i) b[i] = a[i];
    const auto early = a.mid(0,1080);
    const double earlyEnd = end-20*step;
    const auto credits = same(early,b,earlyEnd,end);
    CHECK(endsAt(credits,earlyEnd,end) && credits.first().strong);
    CHECK(endsAt(same(b,early,end,earlyEnd),end,earlyEnd));
    // Credits end at the shorter cut. A logo or extra scene belongs outside
    // the skip range in the longer cut.
    for (int suffix : {25, 39, 60}) {
        const auto shorter = a.mid(0,a.size()-suffix);
        const double cut = end-suffix*step, sound = at(a.size()-suffix);
        CHECK(endsAt(same(shorter,b,cut,end),cut,cut) && endsAt(same(b,shorter,end,cut),cut,cut));
        auto weak = shorter;
        for (int i=400;i<weak.size();++i) weak[i] ^= 31u;
        CHECK(endsAt(same(b,weak,end,cut),sound,sound));
        auto broken = shorter;
        broken.last() = ~broken.last();
        CHECK(endsAt(same(b,broken,end,cut),sound-step,sound-step));
    }
    // The sound stops long before both files do.
    CHECK(endsAt(same(early,b,earlyEnd+10,end+10),at(1080),at(1080)));
    CHECK(normalized("eng")==normalized("en") && normalized("und").isEmpty());
    return 0;
}

// A video with 25 frames a second, of 100 seconds or as long as it says. Each shot is a pattern of its own, from its time on.
// Below zero, it's all in that gray.
struct Shot { double time; int look; double motion = 0; };
static View film(const QList<Shot> &shots, double around, double wide=viewed, double whole=100, int rate=25) {
    constexpr int size=View::size*viewScale*viewScale;
    const Span span{qMax(0.,around-wide),qMin(whole,around+wide)};
    QList<double> times;
    QByteArray frames;
    for (int i=int(std::ceil(span.first*rate)); i<span.second*rate; ++i) {
        const auto *shot=&shots.first();
        for (const auto &s : shots) if (s.time<=double(i)/rate+1e-9) shot=&s;
        times << double(i)/rate;
        // Blocks as large as a pixel of the saved frames. Motion makes the whole picture lighter and darker.
        for (int k=0; k<size; ++k) {
            const int row=k/(View::columns*viewScale)/viewScale, column=k%(View::columns*viewScale)/viewScale;
            const quint32 block=quint32(shot->look*7919+row*31+column*17)*2654435761u;
            frames.append(char(shot->look>0 ? 40+(block>>24)%160+(i%2 ? int(shot->motion) : 0) : -shot->look));
        }
    }
    return viewOf(span,times,frames);
}

static int pictures() {
    const auto near=[](std::optional<double> a, double b) { return a && qAbs(*a-b)<1e-6; };
    // A song from 40 to 70 seconds, with a cut inside it, and in another episode 5 seconds later.
    const QList<Shot> one{{0,1},{38.8,2},{40,3},{41.2,4},{68.7,5},{70,6},{71,7}}, two{{0,11},{43.4,12},{45,3},{46.2,4},{73.7,5},{75,16},{77,17}};
    const auto exact=[&](const QList<Shot> &a, const QList<QList<Shot>> &others, double edge, bool start, double later=5, double saved=viewed) {
        const auto mine=film(a,edge);
        QList<Reference> references;
        for (const auto &b : others) if (const auto r=linedUp(mine,film(b,edge+later,saved).brief(),edge,start,later)) references << *r;
        if (references.size()!=others.size()) qInfo() << others.size()-references.size() << "of" << others.size() << "didn't line up";
        return exactEdge(mine,edge,start,references);
    };
    // Whatever the sound says, within a few seconds, and when the sound and picture of the other are half a second apart.
    for (double off : {-1.5,0.,.7,1.3,3.}) CHECK(near(exact(one,{two},40+off,true),40) && near(exact(one,{two},40+off,true,5.5),40));
    for (double off : {-2.,-1.,0.,1.2,3.}) CHECK(near(exact(one,{two},70+off,false),70) && near(exact(one,{two},70+off,false,4.5),70));
    // Too far away. A cut there belongs to something else.
    CHECK(!near(exact(one,{two},44,true),40) && !near(exact(one,{two},66,false),70));
    // Alone, several cuts are as good as each other. A single one is clear.
    CHECK(!exact(one,{},40.7,true) && !exact(one,{},69.7,false));
    CHECK(near(exact({{0,1},{40,2}},{},40.9,true),40) && near(exact({{0,1},{70,2}},{},69.5,false),70));
    // The song already plays under the last scene, and the credits start too far away. The other episode has no such cut,
    // so the only one near the sound's edge is in that scene.
    const QList<Shot> early{{0,1},{38.2,2},{42.6,3},{45,4}}, credits{{0,11},{47.6,3},{50,4}};
    CHECK(near(exact(early,{},40,true),38.2) && !exact(early,{credits},40,true));
    // Another picture inside means that the other episode can't help.
    const QList<Shot> art{{0,11},{45,23},{46.2,24},{74,25},{75,16}};
    CHECK(!linedUp(film(one,40),film(art,45),40,true,5) && linedUp(film(one,40),film(two,45),40,true,5));
    // When both show the same before it, such as a card, the segment starts with that.
    const QList<Shot> card{{0,1},{38,2},{40,3},{41.2,4}}, same{{0,11},{43,2},{45,3},{46.2,4}};
    CHECK(near(exact(card,{same},40.5,true),38));
    // Another episode has no cut at the start, only at the next one. That one looks clearer, but the segment starts before it.
    CHECK(near(exact({{0,1},{40,3},{40.4,4}},{{{0,11},{44.8,3},{45.4,4}}},40.5,true),40));
    // A flash is no cut, and neither is motion. A fade has none.
    CHECK(film({{0,1},{40,0},{40.08,1}},40).cuts.isEmpty() && film({{0,1,60}},50).cuts.isEmpty());
    // Close to the start or end of what was read, a cut counts too. An opening can come right after the first frames of a file.
    CHECK(film({{0,1},{.12,2}},5).cuts.size()==1 && film({{0,1},{47.9,2}},40).cuts.size()==1);
    CHECK(film({{0,1},{.08,0},{.16,1}},5).cuts.isEmpty());
    const auto cuts=film(one,40).cuts;
    CHECK(cuts.size()==3 && near(cuts[1].time,40));
    // A recording can start over in the middle. Then only the frames before that count, and those later than all of them.
    {
        constexpr int large=View::size*viewScale*viewScale;
        QList<double> times;
        QByteArray frames;
        const auto add=[&](double from, int count, char look) {
            for (int i=0; i<count; ++i) { times << from+i/25.; frames.append(QByteArray(large,look)); }
        };
        add(4,100,40);
        add(0,125,120);
        add(4.98,50,120);
        times << times[99];
        frames.append(QByteArray(large,120));
        const auto view=viewOf({0,8},times,frames);
        CHECK(std::adjacent_find(view.times.cbegin(),view.times.cend(),std::greater_equal<>())==view.times.cend());
        CHECK(view.times.size()==100 && near(view.times.last(),7.96) && view.frames==QByteArray(100*View::size,40) && view.cuts.isEmpty());
        CHECK(view.brief().times.size()<=9);
        // Of two frames at the same time, only the second one is seen. Here that's the first one after a cut.
        times.clear();
        frames.clear();
        add(4,50,40);
        add(6,50,120);
        times[50]=times[49];
        const auto twice=viewOf({0,8},times,frames);
        CHECK(twice.times.size()==99 && std::adjacent_find(twice.times.cbegin(),twice.times.cend(),std::greater_equal<>())==twice.times.cend());
        CHECK(twice.cuts.size()==1 && near(twice.cuts[0].time,times[49]) && twice.frames.mid(49*View::size,View::size)==QByteArray(View::size,120));
    }
    // What is saved: two frames a second and both sides of each cut.
    const auto brief=film(one,40).brief();
    CHECK(brief.times.size()<=33+6 && brief.frames.size()==brief.times.size()*View::size && brief.cuts.size()==3);
    for (double time : {39.96,40.,41.16,41.2}) CHECK(std::any_of(brief.times.cbegin(),brief.times.cend(),[&](double t) { return near(t,time); }));
    // Two saved pieces that overlap are as good as one longer piece, also with a rounding error in between.
    auto later=film(one,43).brief();
    for (auto &time : later.times) time+=1e-9;
    for (auto &cut : later.cuts) cut.time+=1e-9;
    const auto whole=film(one,41.5,9.5).brief();
    for (const auto &joined : {brief.joined(later),later.joined(brief)}) {
        // The first piece also has its last picture.
        CHECK(joined.span==whole.span && joined.cuts.size()==3 && joined.times.size()==whole.times.size()+1);
        CHECK(std::is_sorted(joined.times.cbegin(),joined.times.cend()));
        for (int i=0; i<whole.times.size(); ++i) {
            const auto at=std::find_if(joined.times.cbegin(),joined.times.cend(),[&](double t) { return near(t,whole.times[i]); });
            CHECK(at!=joined.times.cend() && joined.frames.mid((at-joined.times.cbegin())*View::size,View::size)==whole.frames.mid(i*View::size,View::size));
        }
    }
    CHECK(viewOf({0,8},{},{}).times.isEmpty() && !exactEdge({},40,true,{}));

    // The sound finds the song up to 6 seconds late, or loses it as early. The picture is the same as in two other episodes
    // all that time, and it moves, so it's followed to the song's edge.
    constexpr double moves=10;
    const QList<Shot> song{{0,1},{40,3,moves},{60,4,moves},{75,5}}, again{{0,11},{46,3,moves},{66,4,moves},{81,15}},
        third{{0,21},{46,3,moves},{66,4,moves},{81,25}};
    for (double off : {4.,5.,6.})
        CHECK(near(exact(song,{again,third},40+off,true,6),40) && near(exact(song,{again,third},75-off,false,6),75));
    // Further away, there isn't enough of the picture to tell, in this episode or in what is saved of the other ones.
    for (double off : {7.,9.}) CHECK(!exact(song,{again,third},40+off,true,6,12) && !exact(song,{again,third},75-off,false,6,12));
    CHECK(!exact(song,{again,third},45.5,true,6,6) && near(exact(song,{again,third},45.5,true,6,7.1),40));
    // One other episode isn't enough, because it can replay the same scene.
    CHECK(!exact(song,{again},45,true,6) && !exact(song,{again},70,false,6));
    // Another picture on the way there means that the song doesn't go on, also when only one episode shows it, and when
    // what is saved of that one ends before the cut.
    const QList<Shot> other{{0,11},{46,3,moves},{48,13,moves},{49,3,moves},{66,4,moves}};
    CHECK(!exact(song,{other,other},46,true,6) && !exact(song,{again,third,other},46,true,6));
    const QList<Shot> scene{{0,1},{40,3,moves},{65,4,moves},{71,5}}, replay{{0,11},{46,3,moves},{71,4,moves},{77,15}},
        ends{{0,21},{46,3,moves},{71,26,moves},{79,27}}, ends2{{0,31},{46,3,moves},{71,36,moves},{79,37}};
    for (double saved : {6.,7.49,8.}) CHECK(near(exact(scene,{replay,ends,ends2},65,false,6,saved),65));
    // Near the sound's edge, there is a cut with another picture right before it. The sound shows that the song already
    // plays there, so it's followed from the sound's edge.
    const QList<Shot> gap{{0,1},{40,3,moves},{45,6,moves},{46,4,moves},{75,5}}, hole{{0,11},{46,3,moves},{51,16,moves},{52,4,moves},{81,15}},
        hole2{{0,21},{46,3,moves},{51,26,moves},{52,4,moves},{81,25}};
    CHECK(near(exact(gap,{hole,hole2},45,true,6),40));
    // It never grows into the segment next to it. Then the best cut near the sound's edge stays.
    const auto beside=[&](Span room) {
        const auto mine=film(gap,45);
        QList<Reference> references;
        for (const auto &b : {hole,hole2}) if (const auto r=linedUp(mine,film(b,51).brief(),45,true,6)) references << *r;
        return exactEdge(mine,45,true,references,room);
    };
    CHECK(near(beside({39.9,1e9}),40) && near(beside({40.1,1e9}),46) && near(beside({-1e9,39}),46));
    // A still picture proves nothing, such as a card that has another text in each episode. The song starts after it.
    const QList<Shot> still{{0,1},{36,2},{40,3,moves}}, title{{0,11},{42,2},{46,3,moves}}, title2{{0,21},{42,2},{46,3,moves}};
    for (double sound : {40.3,41.,42.}) CHECK(!exact(still,{title,title2},sound,true,6));
    CHECK(!exact({{0,3,moves},{60,2},{65,1}},{{{0,3,moves},{66,2},{71,11}},{{0,3,moves},{66,2},{71,21}}},60,false,6));
    // Not even when it's there for a second only, at any time. The cut after it is no movement.
    for (int time=20; time<30; ++time)
        for (double sound : {5.,5.4,6.}) {
            const auto titled=[&](int look, double later) { return QList<Shot>{{0,look},{time+later,2},{time+later+1,3,moves}}; };
            CHECK(!exact(titled(1,0),{titled(11,6),titled(21,6)},time+sound,true,6));
        }
    // Movement after that second doesn't count for it.
    const auto starting=[&](int look, double later) { return QList<Shot>{{0,look},{40+later,2},{41+later,2,moves}}; };
    CHECK(!exact(starting(1,0),{starting(11,6),starting(21,6)},46,true,6));
    // Neither is a cut between two still pictures.
    const auto stills=[&](int look, double later) {
        return QList<Shot>{{0,look},{40+later,3,moves},{42.4+later,2},{43.4+later,6},{44.4+later,3,moves}};
    };
    CHECK(!exact(stills(1,0),{stills(11,6),stills(21,6)},46,true,6));

    // A segment starts and ends with a dark card. In the other episodes, that's a few frames longer or shorter, and the scenes
    // next to it are nearly as light. So the frames in between look more different than those scenes do.
    const auto carded=[&](bool start, int frames, int rate=25) {
        const double edge=start ? 40.4 : 69.7, off=double(frames)/rate;
        const auto shots=[&](int scene, double later, double off) {
            return start ? QList<Shot>{{0,scene},{40+later+off,-20},{46+later,3}} : QList<Shot>{{0,3},{64+later,-20},{70+later+off,scene}};
        };
        const auto mine=film(shots(-200,0,0),edge,viewed,100,rate);
        QList<Reference> references;
        for (int scene : {-160,-161,-162})
            if (const auto r=linedUp(mine,film(shots(scene,5,off),edge+5,viewed,100,rate).brief(),edge,start,5)) references << *r;
        return references.size()==3 ? exactEdge(mine,edge,start,references) : std::nullopt;
    };
    for (int frames : {-2,-1,0,1,2}) CHECK(near(carded(false,frames),70) && near(carded(true,frames),40));
    // The time counts, not the number of frames.
    for (int frames : {-4,-1,0,1,4}) CHECK(near(carded(false,frames,50),70) && near(carded(true,frames,50),40));
    // Further apart, it's another length and no proof.
    CHECK(!carded(false,-4) && !carded(true,4));
    // Neither is another cut right there, with other pictures on both sides.
    const QList<Shot> dark{{0,3},{64,-20},{70,-200}};
    CHECK(!exact(dark,{{{0,3},{69,-20},{74.84,-45},{74.92,-160}}},69.7,false));
    // Without the frames in between, enough of the picture has to be left.
    const auto left=[&](double from) {
        const auto mine=film(dark,69.7);
        auto view=film({{0,3},{69,-20},{74.96,-160}},74.7).brief();
        for (int i=int(view.times.size()); i--;)
            if (view.times[i]>from && view.times[i]<74.9) { view.times.removeAt(i); view.frames.remove(i*View::size,View::size); }
        const auto r=linedUp(mine,view,69.7,false,5);
        return r ? exactEdge(mine,69.7,false,{*r}) : std::nullopt;
    };
    CHECK(near(left(74.2),70) && !left(73.2));
    // The same where the picture is followed further out, also through a fast scene. There, the next cut is as close as the
    // same one in another episode.
    for (double off : {.04,.08}) {
        const QList<Shot> a{{0,-200},{40,3,moves},{60,4,moves},{75,-200}}, b{{0,-250},{46+off,3,moves},{66,4,moves},{81-off,-250}};
        CHECK(near(exact(a,{b,b},45,true,6),40) && near(exact(a,{b,b},70,false,6),75));
    }
    const auto fast=[&](int look, double later) {
        QList<Shot> shots{{0,look},{40+later,3,moves}};
        for (int i=0; i<9; ++i) shots << Shot{42+later+i*.08,-60-12*i};
        return shots << Shot{42.72+later,3,moves} << Shot{60+later,4,moves};
    };
    CHECK(near(exact(fast(1,0),{fast(11,6),fast(21,6)},45,true,6),40));
    // And where a segment starts with a card that's the same in all episodes but for a little.
    CHECK(near(exact({{0,1},{38,-10},{40,-250},{41.2,4}},{{{0,11},{43,-20},{44.92,-250},{46.2,4}}},40.5,true),38));

    // The credits end on a still card, 5 seconds earlier than in the other episodes, and then a scene starts. The files of
    // the others are over by then.
    struct Other { QList<Shot> shots; double picture=100, more=0; }; // Its file goes on for a little more than its picture.
    const auto ending=[](const QList<Shot> &a, const QList<Other> &others, double edge, Span room={-1e9,1e9}) {
        const auto mine=film(a,edge);
        QList<Reference> references;
        for (const auto &b : others)
            if (auto r=linedUp(mine,film(b.shots,edge+5,viewed,b.picture).brief(),edge,false,5)) {
                r->duration=b.picture+b.more;
                references << *r;
            }
        if (references.size()!=others.size()) qInfo() << others.size()-references.size() << "of" << others.size() << "didn't line up";
        return exactEdge(mine,edge,false,references,room);
    };
    const QList<Shot> last{{0,1},{60,3},{66,4},{75,0},{77,5}}, over{{0,11},{65,3},{71,4}}, over2{{0,21},{65,3},{71,4}};
    for (double off : {.5,1.9,4.,6.}) CHECK(near(ending(last,{{over,80},{over2,80}},75-off),75));
    // A file can be a little longer than its picture, or stop a little sooner.
    for (double more : {.1,.4}) CHECK(near(ending(last,{{over,80,more},{over2,80}},73),75));
    CHECK(near(ending(last,{{over,79.6},{over2,80}},73),75));
    CHECK(!ending(last,{{over,80,.6},{over2,80}},73) && !ending(last,{{over,79.4},{over2,80}},73));
    // Without its last seconds of picture, a file shows nothing, such as an unfinished download that is as long as it will be.
    CHECK(!ending(last,{{over,78,2},{over2,80}},71) && near(ending(last,{{over,80},{over2,80}},71),75));
    // One file isn't enough, also when another episode goes on in black. That one doesn't speak against two files, though.
    const QList<Shot> on{{0,31},{65,3},{71,4},{80,0},{82,35}};
    CHECK(!ending(last,{{over,80}},73) && !ending(last,{{over,80},{on}},73) && near(ending(last,{{over,80},{over2,80},{on}},73),75));
    // Files that stop too early, such as unfinished downloads, don't agree on a cut. Here each one stops at another one.
    const QList<Shot> cards{{0,1},{60,3},{66,4},{73,6},{75,0},{77,5}}, more{{0,11},{65,3},{71,4},{78,6}};
    CHECK(!ending(cards,{{over,78},{more,80}},71) && near(ending(cards,{{more,80},{more,80}},71),75));
    // If they do, an episode that goes on with the same picture shows that the credits aren't over.
    const QList<Shot> goes{{0,31},{65,3},{71,4},{78,6},{88,37}};
    CHECK(near(ending(cards,{{over,78},{over2,78}},71),73) && !ending(cards,{{over,78},{over2,78},{goes}},71));
    // So does another picture in the last second of the card.
    CHECK(!ending(last,{{over,80},{over2,80},{{{0,31},{65,3},{71,4},{79,36}}}},72) && near(ending(last,{{over,80},{over2,80}},72),75));
    // Of two cuts, it's the one next to the end of the files, not one in the scene after it.
    CHECK(near(ending({{0,1},{60,3},{66,4},{74.6,6},{75,5}},{{over,79.65},{over2,79.65}},73),74.6));
    // When the files stop before the cut, the picture has to stay the same until then.
    const auto rolling=[](int look, double later) { return QList<Shot>{{0,look},{60+later,3},{66+later,4,moves},{75+later,0}}; };
    CHECK(!ending(rolling(1,0),{{rolling(11,5),79.6},{rolling(21,5),79.6}},73) && near(ending(last,{{over,79.6},{over2,79.6}},73),75));
    // After black, the cut can be in the next scene.
    const QList<Shot> faded{{0,1},{60,3},{66,4},{73,0},{75,5}}, black{{0,11},{65,3},{71,4},{78,0}};
    CHECK(!ending(faded,{{black,80},{black,80}},72.5));
    // It never grows into the segment next to it.
    CHECK(!ending(last,{{over,80},{over2,80}},73,{-1e9,74.9}) && near(ending(last,{{over,80},{over2,80}},73,{-1e9,75.1}),75));

    // Episodes can disagree on a cut. One where the segment ends or starts there is enough, but not when more of them show the
    // same picture on both sides of it.
    const QList<Shot> outro{{0,1},{60,3},{70,4}}, on1{{0,11},{65,3},{75,4}}, on2{{0,21},{65,3},{75,4}}, off1{{0,31},{65,3},{75,34}},
        off2{{0,41},{65,3},{75,44}}, neither{{0,51},{65,3},{74,54},{75,55}};
    CHECK(near(exact(outro,{off1},70.5,false),70) && near(exact(outro,{off1,on1},70.5,false),70) && near(exact(outro,{on1,off1,off2},70.5,false),70));
    CHECK(!exact(outro,{on1,on2,off1},70.5,false) && !exact(outro,{off1,on1,on2},70.5,false));
    CHECK(near(exact(outro,{on1,neither,off1},70.5,false),70));
    const QList<Shot> intro{{0,1},{30,2},{40,3},{41.2,4}}, from1{{0,11},{35,2},{45,3},{46.2,4}}, from2{{0,21},{35,2},{45,3},{46.2,4}},
        after{{0,31},{45,3},{46.2,4}};
    CHECK(near(exact(intro,{from1,after},40.5,true),40) && !exact(intro,{from1,from2,after},40.5,true));
    // Black doesn't show that it goes on, and neither does a card with another text, or the same picture without a cut.
    const auto follows=[](int look, int inside, int outside, double off=0) {
        const double later=look>1 ? 5 : 0;
        return QList<Shot>{{0,look},{60+later,3},{66+later,4},{68+later,inside},{70+later+off,outside}};
    };
    const auto past=[&](int inside, int outside, int inside2, int outside2, double off=0) {
        return exact(follows(1,inside,outside),{follows(11,inside2,outside2,off),follows(21,inside2,outside2,off),follows(31,inside2,34)},70.5,false);
    };
    CHECK(near(past(3,0,3,0),70) && near(past(3,-15,3,-15),70) && !past(3,-40,3,-40));
    CHECK(near(past(3,-40,3,-53),70) && !past(3,-40,3,-48));
    CHECK(near(past(-50,-60,-55,-55),70) && !past(-50,-60,-50,-60));
    // With another picture before the cut, it's something else.
    CHECK(near(exact(follows(1,-50,-140),{follows(11,-90,-140),follows(21,-90,-140),follows(31,-50,34)},71.6,false),70));
    // The text can appear late, so that most of the pictures are the same without it.
    const auto titled=[&](int look, int text) {
        auto shots=follows(look,3,-40);
        for (int i=1; i<=5; ++i) shots << Shot{(look>1 ? 76.3 : 71.3)+i*.04,-40-text*i};
        return shots;
    };
    CHECK(near(exact(titled(1,0),{titled(11,6),titled(21,6),follows(31,3,34)},70.5,false),70));
    CHECK(!exact(titled(1,6),{titled(11,6),titled(21,6),follows(31,3,34)},70.5,false));
    // When the cut is a little later there, the pictures in between count. When it's the next cut, they don't: it's still the
    // same picture, but one of the few that are saved comes too early.
    CHECK(near(past(3,-40,3,-48,.08),70));
    const auto logos=[](int look, double later, double off) { return QList<Shot>{{0,look},{60+later,3},{70+later,-60},{71+later-off,-230}}; };
    CHECK(!exact(logos(1,0,0),{logos(11,5,.08),logos(21,5,.08),logos(31,5,.08)},70.5,false));
    CHECK(near(exact({{0,1},{60,3},{70,-60},{71,-230}},{{{0,11},{65,3},{75,-60},{75.5,-230}}},70.5,false),70));

    // The credits go on without music until the end of the file, which is no cut. One other episode shows that.
    const auto closing=[](const QList<Shot> &a, double end, const QList<Other> &others, double edge, Span room={-1e9,1e9}) {
        const auto mine=film(a,edge,viewed,end);
        QList<Reference> references;
        for (const auto &b : others)
            if (auto r=linedUp(mine,film(b.shots,edge+5,viewed,b.picture).brief(),edge,false,5)) {
                r->duration=b.picture+b.more;
                references << *r;
            }
        if (references.size()!=others.size()) qInfo() << others.size()-references.size() << "of" << others.size() << "didn't line up";
        return exactEdge(mine,edge,false,references,room,end);
    };
    const auto logo=[](int look, double later, int then=6, double at=90) { return QList<Shot>{{0,look},{60+later,3},{66+later,4},{76+later,5},{at+later,then}}; };
    CHECK(near(closing(logo(1,0),80,{{logo(11,5),85}},75),80) && near(closing(logo(1,0),80,{{logo(11,5)}},75),80));
    CHECK(near(closing(logo(1,0),80,{{logo(11,5),85},{logo(21,5),85},{logo(31,5),79.5}},75),80));
    CHECK(!near(closing(logo(1,0),80,{},75),80) && !closing(logo(1,0),84,{{logo(11,5),89}},75));
    // The other file can be over a little sooner, or show something else by then. What is left has to be the same picture or
    // get black. A short scene after the credits is neither, also when it's dark.
    CHECK(near(closing(logo(1,0),80,{{logo(11,5),82.7}},75),80) && !closing(logo(1,0),80,{{logo(11,5),82.3}},75));
    CHECK(near(closing(logo(1,0),80,{{logo(11,5,16,78)}},75),80) && !near(closing(logo(1,0),80,{{logo(11,5,16,77)}},75),80));
    CHECK(near(closing(logo(1,0,0,79),80,{{logo(11,5),83.5}},75),80) && near(closing(logo(1,0,0,79),80,{{logo(11,5),85}},75),80));
    for (int scene : {6,-120,-15}) for (double at : {78.,78.6,79.4})
        for (double end : {83.,84.,85.}) CHECK(!near(closing(logo(1,0,scene,at),80,{{logo(11,5),end}},75),80));
    for (int scene : {6,-120,-15}) CHECK(!near(closing(logo(1,0,scene,78),80,{{logo(11,5,0,78),85}},75),80));
    // A logo fades out, and the other file is over before that.
    QList<Shot> fading=logo(1,0,-200,77);
    for (int i=0; i<10; ++i) fading << Shot{79+i*.04,-180+20*i};
    CHECK(near(closing(fading,80,{{logo(11,5,-200,77),83.6}},75),80));
    // Before that, no other episode may show something else, also when that starts right away.
    for (double at : {75.,76.,77.}) CHECK(!near(closing(logo(1,0),80,{{logo(11,5),85},{logo(21,5,26,at)}},75),80));
    // A file that goes on after its picture is over shows nothing there.
    CHECK(!near(closing({{0,1},{60,3},{66,4}},80,{{{{0,11},{65,3},{71,4}},81,4}},75),80));
    // It never grows into the segment next to it.
    CHECK(!closing(logo(1,0),80,{{logo(11,5),85}},75,{-1e9,79.9}) && near(closing(logo(1,0),80,{{logo(11,5),85}},75,{-1e9,80}),80));
    // Two files that are over at a cut still show that the credits end there.
    CHECK(near(closing({{0,1},{60,3},{66,4},{75,0}},77,{{over,80},{over2,80}},73),75));
    // The cuts to the logos are two frames apart, so it looks like an end in each of the others.
    CHECK(near(closing(logos(1,0,0),76,{{logos(11,5,.08),81},{logos(21,5,.08),81},{logos(31,5,.08),81}},70.5),76));
    return 0;
}

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    QTemporaryDir dir;
    CHECK(dir.isValid());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,dir.path());
    app.setOrganizationName("EpisodeTest");
    CHECK(!matching() && !recordings() && !positions() && !pictures());
    QRandomGenerator random(20);
    std::atomic_uint generation{1};
    // Saves the fingerprint of an episode that isn't there to be read.
    const auto keep=[&](const QString &folder, const QString &name, const Words &words, double duration) {
        const auto path=dir.filePath(name);
        // A video that is there already stays, for its picture.
        QFile file(path);
        if (!file.exists() && (!file.open(QIODevice::WriteOnly) || file.write("test")!=4)) return QString();
        file.close();
        Print print{Recording::fromFile(path,{1,0,1,""},duration),{{words,0,true}},true,{}};
        print.source.episode=episodeOf(path,{});
        print.source.hash=soundOf(print.parts);
        Library(folder,print.source.episode).save(print);
        return path;
    };
    // Only two of the three episodes share the scene after the opening.
    // Each pair is deliberately too noisy to establish a theme by itself.
    for (int extra : {34, 80}) {
        const auto folder = dir.filePath(QString::number(extra));
        Words theme;
        for (int i=0; i<800; ++i) theme << random.generate();
        for (int i=0; i<3; ++i) {
            Words words;
            for (int j=0; j<2400; ++j) words << random.generate();
            for (int j=0; j<720+(i==1 ? 0 : extra); ++j)
                words[350+40*i+j] = theme[j] ^ (i==0 ? 0 : i==1 ? 7 : 11);
            CHECK(!keep(folder,QString("Scene S01E0%1.mp4").arg(i+1),words,300).isEmpty());
        }
        const auto result = analyze(dir.filePath("Scene S01E01.mp4"),{1,0,1,"jpn"},300,{},folder,generation,1,1);
        CHECK(result.size()==1 && result[0].kind==Kind::Intro);
        CHECK(qAbs(result[0].span.first-(350*step+midpoint))<.01 && qAbs(result[0].span.second-(1070*step+midpoint))<.01);
    }

    // Openings that begin with the file, but are found up to a second later, and one that starts after 5 seconds.
    for (int late : {0, 1, 8, 40}) {
        const auto folder = dir.filePath("start" + QString::number(late));
        Words theme;
        for (int i=0; i<800; ++i) theme << random.generate();
        for (int i=0; i<3; ++i) {
            Words words;
            for (int j=0; j<2400; ++j) words << random.generate();
            for (int j=0; j<800; ++j) words[late+j] = theme[j];
            CHECK(!keep(folder,QString("Start S01E0%1.mp4").arg(i+1),words,300).isEmpty());
        }
        const auto result = analyze(dir.filePath("Start S01E01.mp4"),{1,0,1,""},300,{},folder,generation,1);
        CHECK(result.size()==1 && result[0].kind==Kind::Intro);
        CHECK(late==40 ? qAbs(result[0].span.first-(late*step+midpoint))<.2 : result[0].span.first==0);
    }

    // A file that was deleted, or whose drive is gone, can still be playing. What was found counts, but not for another file
    // in its place.
    {
        const auto path=dir.filePath("Start S01E01.mp4"), away=dir.filePath("away.mp4");
        for (const bool another : {false,true}) {
            const auto found=analyze(path,{1,0,1,""},300,{},dir.filePath("start40"),generation,1,0,[&](const QList<Segment> &, bool settled) {
                if (!settled || !QFile::rename(path,away)) return;
                if (QFile file(path); another && file.open(QIODevice::WriteOnly)) file.write("another file");
            });
            CHECK(QFile::exists(path)==another && found.size()==(another ? 0 : 1));
            CHECK((!another || QFile::remove(path)) && QFile::rename(away,path));
        }
    }

    // Three episodes know an opening without its first 5 seconds, and its picture was compared there. Then two more show
    // that this part belongs to it. The saved start is too late now, and the saved end stays.
    for (int late : {0, 400}) {
        const auto folder = dir.filePath("logos" + QString::number(late));
        Words opening;
        for (int i=0; i<578; ++i) opening << random.generate();
        const auto name=[](int i) { return QString("Logos S01E0%1.mp4").arg(i); };
        const auto put=[&](int i, int size, quint32 change) {
            Words words;
            for (int j=0; j<2400; ++j) words << random.generate();
            for (int j=0; j<size; ++j) words[late+j] = opening[j] ^ (j<40 ? change : 0);
            return !keep(folder,name(i),words,300).isEmpty();
        };
        const auto found=[&] { return analyze(dir.filePath(name(3)),{1,0,1,""},300,{},folder,generation,1); };
        const auto near=[&](double time, int word) { return qAbs(time-(late+word)*step-midpoint)<1; };
        CHECK(put(3,578,0x1f) && put(4,578,0x3e0) && put(5,578,0x7c00));
        const auto part=found();
        CHECK(part.size()==1 && near(part[0].span.first,40) && near(part[0].span.second,578));
        const Span exact{part[0].span.first+.4,part[0].span.second-.4};
        const auto own=Recording::fromFile(dir.filePath(name(3)),{1,0,1,""},300);
        Library library(folder,episodeOf(own.path,{}));
        for (auto &theme : library.themes)
            for (auto &member : theme.members) if (member.source.sameFile(own)) {
                member.places.first().exact=exact;
                member.places.first().compared=true;
                library.save(theme);
            }
        const auto compared=found();
        CHECK(compared.size()==1 && compared[0].span==exact && compared[0].startCut && compared[0].endCut);
        CHECK(put(1,268,0) && put(2,268,0));
        const auto whole=found();
        CHECK(whole.size()==1 && whole[0].span.second==exact.second && whole[0].endCut);
        CHECK(late ? near(whole[0].span.first,0) && !whole[0].startCut : whole[0].span.first==0 && whole[0].startCut);
    }

    // Endings of 700 words in files of ten minutes. from and to say which of the words around the ending a file has.
    // 100 to 800 is the ending itself.
    struct File { QString name; int from, to; quint32 noise; };
    Words credits700;
    for (int i=0; i<1000; ++i) credits700 << random.generate();
    const auto fill=[&](const QString &folder, const File &f, int place) {
        Words words;
        for (int i=0; i<4800; ++i) words << random.generate();
        for (int i=f.from; i<f.to; ++i) words[place+i] = credits700[i] ^ f.noise;
        return keep(folder,f.name,words,600);
    };
    const auto outro=[&](const QString &path, const QString &folder) { return endingOf(analyze(path,{1,0,1,""},600,{},folder,generation,1)); };
    const auto ending=[](Span found, int place, int from, int to) {
        const Span expected{(place+from)*step+midpoint,(place+to)*step+midpoint};
        if (qAbs(found.first-expected.first)>1 || qAbs(found.second-expected.second)>1) qCritical() << "Found" << found << "instead of" << expected;
        return qAbs(found.first-expected.first)<=1 && qAbs(found.second-expected.second)<=1;
    };
    // The last scenes of the first two episodes share 9 seconds of music right before the ending. The third shares
    // only the ending with them. That is where the button belongs, whether Player compares all three or
    // has learned the ending from two of them.
    {
        const auto folder=dir.filePath("music");
        const auto first=fill(folder,{"Music S01E01.mp4",27,800,0},3700);
        CHECK(!fill(folder,{"Music S01E02.mp4",27,800,31},3650).isEmpty() && !fill(folder,{"Music S01E03.mp4",100,800,0},3600).isEmpty());
        CHECK(ending(outro(first,folder),3700,100,800));
    }
    {
        const auto folder=dir.filePath("learned");
        const auto learner=fill(folder,{"Learned S01E01.mp4",27,800,0},3700);
        CHECK(!fill(folder,{"Learned S01E02.mp4",100,800,0},3600).isEmpty());
        CHECK(ending(outro(learner,folder),3700,100,800));
        const auto next=fill(folder,{"Learned S01E03.mp4",27,800,31},3650);
        CHECK(ending(outro(next,folder),3650,100,800));
    }
    // An older theme that is 7 seconds shorter than the ending, because one of its episodes cuts it, doesn't cut
    // it for the next two. Nor does it when the shared music gets in the way as well.
    for (const bool music : {false,true}) {
        const QString name=music ? "Both S01E0%1.mp4" : "Short S01E0%1.mp4", folder=dir.filePath(music ? "both" : "short");
        const auto learner=fill(folder,{name.arg(1),100,800,0},3700);
        CHECK(!fill(folder,{name.arg(2),100,740,0},3600).isEmpty());
        CHECK(ending(outro(learner,folder),3700,100,740));
        const auto next=fill(folder,{name.arg(3),music ? 27 : 100,800,0},3650);
        if (music) CHECK(!fill(folder,{name.arg(4),27,800,31},3620).isEmpty());
        CHECK(!fill(folder,{name.arg(5),100,800,0},3750).isEmpty());
        CHECK(ending(outro(next,folder),3650,100,800));
    }
    // One of three episodes has only the first half of the ending. That half is what they all share.
    {
        const auto folder=dir.filePath("piece");
        const auto first=fill(folder,{"Piece S01E01.mp4",40,800,0},3700);
        CHECK(!fill(folder,{"Piece S01E02.mp4",100,800,31},3650).isEmpty() && !fill(folder,{"Piece S01E03.mp4",100,450,0},3600).isEmpty());
        CHECK(ending(outro(first,folder),3700,100,450));
    }

    if (QStandardPaths::findExecutable("ffmpeg").isEmpty() || QStandardPaths::findExecutable("ffprobe").isEmpty()) {
        qInfo("Skipping decoded audio fixture. FFmpeg tools unavailable.");
        return 0;
    }
    const QString cache=dir.filePath("cache");
    auto test = [&](int i, const QStringList &files, const QString &dest) {
        return analyze(dir.filePath(QString("Series S01E0%1.wav").arg(i+1)),{0,0,1,""},seconds,files,dest,generation,1);
    };
    const QStringList names{"Series S01E01.wav","Series S01E02.wav","Series S01E03.wav","Series S01E04.wav"};
    for (int i=0; i<names.size(); ++i) CHECK(episode(dir.filePath(names[i]),i));
    auto check = [](const QList<Segment> &r, int i) {
        qInfo() << "Episode" << i << openingOf(r) << endingOf(r);
        return qAbs(openingOf(r).first-opens-i*13)<2 && qAbs(openingOf(r).second-opens-32-i*13)<2 &&
               qAbs(endingOf(r).first-ends-i*13)<2 && qAbs(endingOf(r).second-ends-48-i*13)<2;
    };
    const auto prints = [](const QString &folder) { return QDir(folder).entryList({"*.print"}).size(); };
    CHECK(!openingOf(test(0,{},cache)).second);
    CHECK(prints(cache)==1);
    CHECK(!openingOf(test(0,{},cache)).second);
    CHECK(check(test(0,names,{}),0));
    // The three nearest files are no help here. The next ones are, but only as many as needed are read.
    const QStringList season{"Far S01E01.wav","Far S01E02.wav","Far S01E03.wav","Far S01E04.wav","Far S01E05.wav","Far S01E06.wav","Far S01E07.wav"};
    for (int i=0; i<season.size(); ++i) {
        if (i==0 || i>3) CHECK(QFile::copy(dir.filePath(names[i==0 ? 0 : i-3]),dir.filePath(season[i])));
        else CHECK(write(dir.filePath(season[i]),music(seconds,100+i)));
    }
    const auto farCache=dir.filePath("far-cache");
    CHECK(check(analyze(dir.filePath(season[0]),{0,0,1,""},seconds,season,farCache,generation,1),0));
    qInfo() << "Read" << prints(farCache) << "of" << season.size();
    CHECK(prints(farCache)<season.size());
    // Without episode numbers, files belong together by their folder, whichever path leads there.
    CHECK(QDir(dir.path()).mkdir("films"));
    const QStringList films{"One.wav","Two.wav","Three.wav"};
    for (int i=0; i<films.size(); ++i) CHECK(QFile::copy(dir.filePath(names[i]),dir.filePath("films/"+films[i])));
    CHECK(check(analyze(dir.filePath("films/../films/One.wav"),{0,0,1,""},seconds,films,{},generation,1),0));
    // Two of them share one scene in the middle, as when one replays it. That takes a third episode to be a break. The second
    // one from another encoder isn't one, and neither is its dub, which has the same music in some places.
    CHECK(QDir(dir.path()).mkdir("replay"));
    const auto replay=[&](const QString &name) { return dir.filePath("replay/"+name); };
    const auto scene=music(30,778);
    QList<QByteArray> told;
    for (int i=0; i<4; ++i) {
        told << music(seconds,300+i);
        if (i!=2) told[i].replace((190+i*7)*22050,scene.size(),scene);
        CHECK(write(replay(films.value(i,"Four.wav")),told[i]));
    }
    auto dub=told[1];
    const auto voices=music(seconds,310);
    for (int i=0; i<seconds; ++i) if (i%10>=5 && (i<195 || i>=229)) dub.replace(i*22050,22050,voices.mid(i*22050,22050));
    CHECK(write(replay("Dub.wav"),dub));
    QStringList copies{"Dub.wav"};
    for (const char *codec : {"libmp3lame","aac","mp2","libopus"}) {
        copies << QString(codec)+".mka";
        CHECK(execute("ffmpeg",{"-nostdin","-loglevel","error","-i",replay("Two.wav"),"-c:a",codec,"-ar",
            codec==QString("libopus") ? "48000" : "22050","-b:a","96k",replay(copies.last())})==0);
    }
    const auto replayed=[&](const QStringList &files) { return analyze(replay("One.wav"),{0,0,1,""},seconds,files,{},generation,1); };
    for (const auto &copy : std::as_const(copies)) {
        const auto found=replayed(films+QStringList{copy});
        for (const auto &s : found) qCritical() << copy << "made" << s.span;
        CHECK(found.isEmpty());
    }
    const auto third=replayed({"One.wav","Two.wav","Four.wav"});
    CHECK(third.size()==1 && third[0].kind==Kind::Break && qAbs(third[0].span.first-190)<2 && qAbs(third[0].span.second-220)<2);
    // A silent English track must never inherit the Japanese opening,
    // even after the other track has populated the cache.
    const QStringList dual{"Dub S01E01.mkv","Dub S01E02.mkv","Dub S01E03.mkv"};
    for (int i=0; i<dual.size(); ++i) {
        CHECK(execute("ffmpeg",{"-nostdin","-loglevel","error",
            "-f","lavfi","-i","anullsrc=r=11025:cl=mono","-i",dir.filePath(names[i]),
            "-map","0:a","-map","1:a","-t",QString::number(seconds),"-c:a","pcm_s16le",
            "-metadata:s:a:0","language=eng","-metadata:s:a:1","language=jpn",dir.filePath(dual[i])})==0);
    }
    const auto dubCache=dir.filePath("dub-cache");
    const auto dubbed=[&](Track track) {
        return analyze(dir.filePath(dual.first()),track,seconds,dual,dubCache,generation,1);
    };
    CHECK(check(dubbed({1,1,2,"jpn"}),0));
    const auto silent=dubbed({0,0,2,"eng"});
    CHECK(!openingOf(silent).second && !endingOf(silent).second);
    CHECK(check(dubbed({1,1,2,"ja"}),0));
    // One episode of a Japanese season is tagged as English. It must learn from
    // its neighbors, and meet the theme they learned without it.
    const QStringList tagged{"Tag S01E01.mka","Tag S01E02.mka","Tag S01E03.mka","Tag S01E04.mka"};
    for (int i=0; i<tagged.size(); ++i)
        CHECK(execute("ffmpeg",{"-nostdin","-loglevel","error","-i",dir.filePath(names[i]),"-c:a","copy",
            "-metadata:s:a:0",i==0 ? "language=eng" : "language=jpn",dir.filePath(tagged[i])})==0);
    const auto sole=[&](int i, const QStringList &files, const QString &dest) {
        return analyze(dir.filePath(tagged[i]),{0,0,1,i==0 ? "eng" : "jpn"},seconds,files,dest,generation,1);
    };
    CHECK(check(sole(0,tagged,{}),0));
    const auto tagCache=dir.filePath("tag-cache");
    CHECK(check(sole(1,tagged.mid(1),tagCache),1));
    CHECK(check(sole(0,{},tagCache),0));
    // Opened first, the mislabeled episode leads the theme. A dual-audio file
    // still meets it in Japanese, and its silent English track does not.
    const auto ledCache=dir.filePath("led-cache");
    CHECK(check(sole(0,tagged,ledCache),0));
    const auto led=dir.filePath("Tag S01E05.mkv");
    CHECK(QFile::copy(dir.filePath(dual[2]),led));
    CHECK(check(analyze(led,{1,1,2,"jpn"},seconds,{},ledCache,generation,1),2));
    const auto quiet=analyze(led,{0,0,2,"eng"},seconds,{},ledCache,generation,1);
    CHECK(!openingOf(quiet).second && !endingOf(quiet).second);
    // The silent track of a neighbor, played last, must not hide its Japanese
    // track. That one may be in the cache too, or only in the folder.
    for (bool cached : {true,false}) {
        const auto playedCache=dir.filePath(cached ? "played-cache" : "silent-cache");
        const auto neighbor=dir.filePath(dual[1]);
        if (cached) analyze(neighbor,{1,1,2,"jpn"},seconds,{},playedCache,generation,1);
        analyze(neighbor,{0,0,2,"eng"},seconds,{},playedCache,generation,1);
        CHECK(prints(playedCache)==(cached ? 2 : 1));
        const QStringList folder = cached ? QStringList{} : dual.mid(1);
        CHECK(check(analyze(dir.filePath(dual[2]),{1,1,2,"jpn"},seconds,folder,playedCache,generation,1),2));
    }
    // A single track also meets the second track of dual-audio neighbors.
    const auto lone=dir.filePath("Dub S01E04.wav");
    CHECK(QFile::copy(dir.filePath(names[3]),lone));
    CHECK(check(analyze(lone,{0,0,1,"jpn"},seconds,dual+QStringList{"Dub S01E04.wav"},{},generation,1),3));
    // Two releases of one episode share its scenes, so a match between them is
    // no theme, however they spell the title. The next episode does count.
    for (const QString &other : {"Twin - S1E01 - dub.wav","Twin 1x02.wav"}) {
        const auto first=dir.filePath("The Twin S01E01.wav"), second=dir.filePath(other), twinCache=second+"-cache";
        CHECK((QFile::exists(first) || QFile::copy(dir.filePath(names[1]),first)) && QFile::copy(dir.filePath(names[2]),second));
        analyze(first,{0,0,1,"jpn"},seconds,{},twinCache,generation,1);
        const auto twin=analyze(second,{0,0,1,"spa"},seconds,{},twinCache,generation,1);
        CHECK(other.contains("1x02") ? check(twin,2) : !openingOf(twin).second && !endingOf(twin).second);
    }
    // Times follow the picture when the audio starts late or has a gap. The
    // second episode has its opening at 19 s and its ending at 314 s.
    const QStringList picture{"-f","lavfi","-i","color=black:s=32x32:r=5:d="+QString::number(seconds)};
    const auto make=[&](const QString &name, const QStringList &before, const QStringList &after) {
        return execute("ffmpeg",QStringList{"-nostdin","-loglevel","error"}+picture+before+
            QStringList{"-i",dir.filePath(names[1]),"-map","0:v","-map","1:a","-c:v","mpeg2video","-r","25"}+
            after+QStringList{dir.filePath(name)})==0;
    };
    const auto began=[&](const QString &name) {
        MediaProcess probe;
        probe.start("ffprobe",{"-v","error","-show_entries","format=start_time","-of","csv=p=0",dir.filePath(name)});
        return probe.waitForFinished(30000) ? probe.readAllStandardOutput().trimmed().toDouble() : -1;
    };
    const auto placed=[](const QList<Segment> &r, double opening, double ending) {
        const bool ok = qAbs(openingOf(r).first-opening)<2 && qAbs(openingOf(r).second-opening-32)<2 &&
                        qAbs(endingOf(r).first-ending)<2 && qAbs(endingOf(r).second-ending-48)<2;
        if (!ok) qCritical() << openingOf(r) << endingOf(r) << "instead of" << opening << ending;
        return ok;
    };
    const auto lateCache=dir.filePath("late-cache");
    const auto timed=[&](const QString &name, double duration) {
        return analyze(dir.filePath(name),{1,0,1,""},duration,{},lateCache,generation,1,began(name));
    };
    // A neighbor in the folder has its own start time. TS files begin after 0.
    CHECK(make("Series S01E07.ts",{"-itsoffset","8"},{"-c:a","mp2","-ar","22050"}) && began("Series S01E07.ts")>1);
    CHECK(check(test(0,{names[0],"Series S01E07.ts",names[2]},lateCache),0));
    CHECK(placed(timed("Series S01E07.ts",seconds+8),27,322));
    CHECK(trim(lateCache,0)==0 && check(test(0,names,lateCache),0));
    CHECK(placed(timed("Series S01E07.ts",seconds+8),27,322));
    const QStringList pcm{"-c:a","pcm_s16le"};
    CHECK(make("Series S01E08.mkv",{"-itsoffset","8"},pcm) && placed(timed("Series S01E08.mkv",seconds+8),27,322));
    CHECK(make("Series S01E09.mkv",{},pcm+QStringList{"-output_ts_offset","5"}) && began("Series S01E09.mkv")>4);
    CHECK(placed(timed("Series S01E09.mkv",seconds),19,314));
    // Nothing recorded for a while before the opening, then before the ending.
    for (const auto &[name,from,to] : {std::tuple("Series S01E10.mkv",5,12),std::tuple("Series S01E11.mkv",290,300)}) {
        const auto drop=QString("noise=drop=gte(pts*tb\\,%1)*lt(pts*tb\\,%2)").arg(from).arg(to);
        CHECK(make(name,{},pcm+QStringList{"-bsf:a",drop}) && placed(timed(name,seconds),19,314));
    }
    // The opening begins one second after the file does, and the ending stops one second before it.
    CHECK(execute("ffmpeg",{"-nostdin","-loglevel","error","-ss","18","-t","345","-i",dir.filePath(names[1]),dir.filePath("Series S01E13.wav")})==0);
    const auto tight=analyze(dir.filePath("Series S01E13.wav"),{0,0,1,""},345,{},lateCache,generation,1);
    CHECK(tight.size()==2 && tight[0].span.first==0 && tight[0].startCut && tight[1].span.second==345 && tight[1].endCut);
    // Four episodes with a 12-second card in the middle, each 13 seconds later than in the one before. In the picture,
    // it's there from 0.4 seconds before its sound until 0.4 seconds after it, with other cuts around it.
    {
        const auto card=music(12,777);
        const auto name=[](int i) { return QString("Card S01E0%1.mkv").arg(i+1); };
        const auto begins=[](int i) { return 199.6+i*13; };
        const auto sound=dir.filePath("card.wav");
        for (int i=0; i<4; ++i) {
            auto bytes=music(seconds,100+i);
            bytes.replace((200+i*13)*22050,card.size(),card);
            CHECK(write(sound,bytes));
            QStringList boxes;
            const auto box=[&](double from, double to, const char *area) {
                boxes << QString("drawbox=%1:color=white:t=fill:enable=gte(t\\,%2)*lt(t\\,%3)").arg(area).arg(from-.02).arg(to-.02);
            };
            // The scenes next to it are other ones in each episode.
            const char *scenes[]{"x=0:y=0:w=64:h=32","x=0:y=32:w=64:h=32","x=16:y=0:w=32:h=64","x=0:y=16:w=64:h=32"};
            box(150,begins(i)-.6,scenes[i]);
            box(begins(i)-.6,begins(i),scenes[(i+1)%4]);
            box(begins(i),begins(i)+12.8,"x=0:y=0:w=32:h=64");
            box(begins(i)+12.8,begins(i)+13.4,scenes[(i+2)%4]);
            box(begins(i)+13.4,280,scenes[i]);
            // Their times begin at 5 seconds, or later.
            CHECK(execute("ffmpeg",{"-nostdin","-loglevel","error","-f","lavfi","-i","color=black:s=64x64:r=25:d="+QString::number(seconds),
                "-i",sound,"-vf",boxes.join(','),"-map","0:v","-map","1:a","-c:v","mpeg2video","-c:a","pcm_s16le",
                "-output_ts_offset",QString::number(5+i),dir.filePath(name(i))})==0 && began(name(i))>4);
        }
        const auto cardCache=dir.filePath("card-cache");
        QList<Segment> first;
        const auto play=[&](int i, const QStringList &folder, const QString &store) {
            first.clear();
            return analyze(dir.filePath(name(i)),{1,0,1,""},seconds,folder,store,generation,1,began(name(i)),[&](const QList<Segment> &found, bool) {
                if (first.isEmpty()) first=found;
            });
        };
        const auto cut=[&](const QList<Segment> &found, int i) {
            const bool ok=found.size()==1 && found[0].kind==Kind::Break && found[0].startCut && found[0].endCut &&
                qAbs(found[0].span.first-begins(i))<.001 && qAbs(found[0].span.second-begins(i)-12.8)<.001;
            if (!ok) for (const auto &s : found) qCritical() << "Card" << s.span << s.startCut << s.endCut << "instead of" << begins(i);
            return ok;
        };
        const auto views=[&](const QString &store) { return QDir(store).entryList({"*.views"}).size(); };
        const QStringList three{name(0),name(1),name(2)};
        CHECK(cut(play(0,three,cardCache),0) && views(cardCache)==3);
        // It shows before the picture is read, and at once with the exact times when the episode is opened again.
        CHECK(first.size()==1 && !first[0].startCut && !first[0].endCut);
        CHECK(cut(play(0,three,cardCache),0) && cut(first,0));
        // The next one is prepared, so its times are exact from the start.
        prepare(dir.filePath(name(1)),{1,0,1,""},three,cardCache,generation,1);
        first.clear();
        CHECK(cut(play(1,three,cardCache),1) && cut(first,1));
        // Without its picture, the sound decides.
        const auto heard=dir.filePath("Card S01E05.wav");
        CHECK(QFile::rename(sound,heard));
        const auto only=analyze(heard,{0,0,1,""},seconds,{},cardCache,generation,1);
        CHECK(only.size()==1 && !only[0].startCut && !only[0].endCut && qAbs(only[0].span.first-239)<1.5);
        // The other files are gone. What was saved of their picture is enough for a new episode.
        const auto soundCache=dir.filePath("card-sound");
        CHECK(QDir().mkpath(soundCache));
        for (const auto &file : QDir(cardCache).entryList({"*.print"}))
            CHECK(QFile::copy(QDir(cardCache).filePath(file),QDir(soundCache).filePath(file)));
        for (const auto &file : three) CHECK(QFile::rename(dir.filePath(file),dir.filePath("away "+file)));
        CHECK(cut(play(3,{name(3)},cardCache),3));
        // Without that, its own picture has too many cuts there. It's compared as soon as the others are back.
        const auto alone=play(3,{name(3)},soundCache);
        CHECK(alone.size()==1 && !alone[0].startCut);
        for (const auto &file : three) CHECK(QFile::rename(dir.filePath("away "+file),dir.filePath(file)));
        CHECK(cut(play(3,three+QStringList{name(3)},soundCache),3));
        // Each of the others asked for its picture at a slightly different time, and it's still saved as one piece.
        for (const auto &file : three) {
            const auto path=dir.filePath(file);
            const auto pieces=Library(cardCache,episodeOf(path,{})).views(Recording::fromFile(path,{1,0,1,""},seconds));
            CHECK(pieces.size()==1 && length(pieces[0].span)<12.8+2*viewed+3);
        }
        // A damaged file is ignored, such as one with its times in another order.
        {
            const auto path=dir.filePath(name(3));
            const auto own=[&] { return Library(soundCache,episodeOf(path,{})).views(Recording::fromFile(path,{1,0,1,""},seconds)); };
            CHECK(own().size()==1);
            for (const auto &name : QDir(soundCache).entryList({"*.views"})) {
                QFile file(QDir(soundCache).filePath(name));
                CHECK(file.open(QIODevice::ReadWrite));
                auto object=QJsonDocument::fromJson(file.readAll()).object();
                auto items=object["views"].toArray();
                auto item=items[0].toObject();
                QJsonArray turned;
                for (const auto &time : item["times"].toArray()) turned.prepend(time);
                item["times"]=turned;
                items[0]=item;
                object["views"]=items;
                CHECK(file.resize(0) && file.seek(0) && file.write(QJsonDocument(object).toJson(QJsonDocument::Compact))>0);
            }
            CHECK(own().isEmpty());
        }
        // Without space for everything, the pictures go first.
        const auto prints=[&] { return QDir(cardCache).entryList({"*.print","*.theme"}).size(); };
        const auto kept=prints(), pictures=views(cardCache);
        CHECK(trim(cardCache,trim(cardCache,1000000000)-1)>0 && prints()==kept && views(cardCache)==pictures-1);
        // No picture is read again when they are gone.
        for (const auto &file : QDir(soundCache).entryList({"*.views"})) CHECK(QFile::remove(QDir(soundCache).filePath(file)));
        CHECK(cut(play(3,three+QStringList{name(3)},soundCache),3) && !views(soundCache));
        CHECK(!trim(cardCache,0) && !views(cardCache));
    }
    // Here the picture already starts 5 seconds before the sound that all five have in common. So does the segment.
    {
        const auto common=music(30,778), previous=music(14,779);
        const auto begins=[](int i) { return 188+i*13; };
        const auto sound=dir.filePath("ahead.wav");
        QStringList all;
        for (int i=0; i<5; ++i) {
            auto bytes=music(seconds,200+i);
            bytes.replace((begins(i)+5)*22050,common.size(),common);
            // In the first and the last two, another segment still plays there.
            if (i!=1 && i!=2) bytes.replace((begins(i)-12)*22050,previous.size(),previous);
            CHECK(write(sound,bytes));
            const auto during=[](double from, double to) { return QString(":enable=gte(t\\,%1)*lt(t\\,%2)").arg(from-.02).arg(to-.02); };
            const char *scenes[]{"x=0:y=0:w=64:h=32","x=0:y=32:w=64:h=32","x=16:y=0:w=32:h=64","x=0:y=16:w=64:h=32","x=0:y=0:w=32:h=64"};
            const auto scene=QString("drawbox=%1:color=white:t=fill").arg(scenes[i]);
            // A wide stripe that moves to the left.
            const auto moving=QString("geq=lum=255*lt(mod(X+(T-%1)*40\\,64)\\,24):cb=128:cr=128").arg(begins(i));
            const QStringList filters{scene+during(150,begins(i)),moving+during(begins(i),begins(i)+35),scene+during(begins(i)+35,300)};
            all << QString("Ahead S01E0%1.mkv").arg(i+1);
            CHECK(execute("ffmpeg",{"-nostdin","-loglevel","error","-f","lavfi","-i","color=black:s=64x64:r=25:d="+QString::number(seconds),
                "-i",sound,"-vf",filters.join(','),"-map","0:v","-map","1:a","-c:v","mpeg2video","-c:a","pcm_s16le",dir.filePath(all.last())})==0);
        }
        const auto starts=[&](const QStringList &files, const QString &cache, int segments, bool ahead, const QString &folder={}) {
            bool early=false, end=true;
            const auto found=analyze(dir.filePath(folder+files[0]),{1,0,1,""},seconds,files,dir.filePath(cache),generation,1,0,[&](const QList<Segment> &now, bool) {
                if (now.size()!=segments) return;
                early |= now.last().span.first<begins(0)+4;
                end &= now.last().endCut;
            });
            for (const auto &s : found) qInfo() << "Ahead" << s.span << s.startCut << s.endCut << "from" << begins(0);
            if (found.size()!=segments || qAbs(found.last().span.second-begins(0)-35)>.001) return false;
            const auto &last=found.last();
            // With another segment before it, no update has the earlier start, and all have the end that was already sure.
            return ahead ? last.startCut && qAbs(last.span.first-begins(0))<.001 : last.span.first>begins(0)+4 && !early && (segments==1 || end);
        };
        // A dub of the second one is no other episode, and the third one has no picture here.
        const QString dub="Ahead S01E02 - dub.mkv", heard="Ahead S01E03.wav";
        CHECK(QFile::copy(dir.filePath(all[1]),dir.filePath(dub)));
        CHECK(execute("ffmpeg",{"-nostdin","-loglevel","error","-i",dir.filePath(all[2]),"-vn","-c:a","copy",dir.filePath(heard)})==0);
        CHECK(starts({all[0],all[1],dub,heard},"ahead-dub-cache",1,false));
        // Nor is a copy of a file without a number, also from another encoder.
        CHECK(QDir(dir.path()).mkdir("ahead"));
        const QStringList films{"One.mkv","Two.mkv","Copy.mkv","Encoded.mkv","Three.wav"};
        for (int i : {0,1,2,4}) CHECK(QFile::copy(dir.filePath(i==4 ? heard : all[qMin(i,1)]),dir.filePath("ahead/"+films[i])));
        CHECK(execute("ffmpeg",{"-nostdin","-loglevel","error","-i",dir.filePath(all[1]),"-c:v","copy","-c:a","mp2","-ar","22050",dir.filePath("ahead/"+films[3])})==0);
        CHECK(starts(films,"ahead-films-cache",1,false,"ahead/"));
        CHECK(starts(all.mid(0,3),"ahead-cache",1,true));
        // The last two show that another segment plays there. It isn't lost, and the start goes back.
        CHECK(starts(all,"ahead-cache",2,false));
        // It isn't saved any longer either.
        const auto own=Recording::fromFile(dir.filePath(all[0]),{1,0,1,""},seconds);
        const auto saved=Library(dir.filePath("ahead-cache"),episodeOf(own.path,{}));
        CHECK(saved.themes.size()==2);
        for (const auto &theme : saved.themes)
            for (const auto &place : theme.member(own)->places) CHECK(!place.exact.second || qAbs(place.exact.first-begins(0))>4);
    }
    // The sound of an ending fades out on a still card. The first episode goes on with a scene after it, and the files of the
    // others are over then.
    {
        const auto credits=music(32,780)+QByteArray(3*22050,0);
        constexpr int whole=400;
        const auto begins=[](int i) { return i ? 315+5*i : 310; };
        const auto length=[&](int i) { return i ? begins(i)+35 : whole; };
        const auto sound=dir.filePath("still.wav");
        QStringList all;
        for (int i=0; i<3; ++i) {
            auto bytes=music(length(i),300+i);
            bytes.replace(begins(i)*22050,credits.size(),credits);
            CHECK(write(sound,bytes));
            const auto during=[](double from, double to) { return QString(":enable=gte(t\\,%1)*lt(t\\,%2)").arg(from-.02).arg(to-.02); };
            const char *scenes[]{"x=0:y=0:w=64:h=32","x=0:y=32:w=64:h=32","x=16:y=0:w=32:h=64"};
            const auto box=[](const char *area) { return QString("drawbox=%1:color=white:t=fill").arg(area); };
            all << QString("Still S01E0%1.mkv").arg(i+1);
            const QStringList filters{box(scenes[i])+during(150,begins(i)),box("x=0:y=16:w=64:h=32")+during(begins(i),begins(i)+15),
                box("x=0:y=0:w=32:h=64")+during(begins(i)+15,begins(i)+35),box(scenes[i])+during(begins(i)+37,whole+1)};
            CHECK(execute("ffmpeg",{"-nostdin","-loglevel","error","-f","lavfi","-i","color=black:s=64x64:r=25:d="+QString::number(length(i)),
                "-i",sound,"-vf",filters.join(','),"-map","0:v","-map","1:a","-c:v","mpeg2video","-c:a","pcm_s16le",dir.filePath(all.last())})==0);
        }
        const auto stops=[&](const QStringList &files, const QString &cache, bool atCut, const QString &folder={}) {
            const auto found=analyze(dir.filePath(folder+files[0]),{1,0,1,""},whole,files,dir.filePath(cache),generation,1);
            for (const auto &s : found) qInfo() << "Still" << s.span << s.startCut << s.endCut << "until" << begins(0)+35;
            if (found.size()!=1 || found[0].kind!=Kind::Outro) return false;
            const double end=found[0].span.second;
            return atCut ? found[0].endCut && qAbs(end-begins(0)-35)<.001 : !found[0].endCut && end>begins(0)+30 && end<begins(0)+34.8;
        };
        CHECK(stops(all,"still-cache",true));
        // The second one with a dub, and only the sound of the third one: that's the picture of one other episode.
        const QString dub="Still S01E02 - dub.mkv", heard="Still S01E03.wav";
        CHECK(QFile::copy(dir.filePath(all[1]),dir.filePath(dub)));
        CHECK(execute("ffmpeg",{"-nostdin","-loglevel","error","-i",dir.filePath(all[2]),"-vn","-c:a","copy",dir.filePath(heard)})==0);
        CHECK(stops({all[0],all[1],dub,heard},"still-dub-cache",false));
        // Copies of a file without a number are one episode too, also from another encoder.
        CHECK(QDir(dir.path()).mkdir("still"));
        const QStringList films{"One.mkv","Two.mkv","Copy.mkv","Encoded.mkv","Three.wav"};
        for (int i : {0,1,2,4}) CHECK(QFile::copy(dir.filePath(i==4 ? heard : all[qMin(i,1)]),dir.filePath("still/"+films[i])));
        CHECK(execute("ffmpeg",{"-nostdin","-loglevel","error","-i",dir.filePath(all[1]),"-c:v","copy","-c:a","mp2","-ar","22050",dir.filePath("still/"+films[3])})==0);
        CHECK(stops(films,"still-films-cache",false,"still/"));
        // The third one stops in the middle of the card, because it's damaged or still being downloaded. What there is of it
        // says how long it is, or how long it should be.
        CHECK(QDir(dir.path()).mkdir("early") && QDir(dir.path()).mkdir("part"));
        for (const auto &folder : {QString("early/"),QString("part/")})
            for (int i : {0,1}) CHECK(QFile::copy(dir.filePath(all[i]),dir.filePath(folder+all[i])));
        CHECK(execute("ffmpeg",{"-nostdin","-loglevel","error","-i",dir.filePath(all[2]),"-t",QString::number(length(2)-4),"-c","copy",dir.filePath("early/"+all[2])})==0);
        CHECK(stops(all,"still-early-cache",false,"early/"));
        QFile part(dir.filePath("part/"+all[2]));
        CHECK(QFile::copy(dir.filePath(all[2]),part.fileName()) && part.resize(part.size()*98/100));
        CHECK(stops(all,"still-part-cache",false,"part/"));
    }
    // Three episodes match each other only 10 seconds after an opening starts, and two more have that start. The picture
    // still gives both edges. The fingerprints are made up, and there are other cuts next to those of the opening.
    {
        const auto name=[](int i) { return QString("Cuts S01E0%1.mkv").arg(i); };
        const auto begins=[](int i) { return 50.+2*i; };
        const auto folder=dir.filePath("cuts-cache");
        Words opening;
        for (int i=0; i<578; ++i) opening << random.generate();
        QStringList all;
        for (int i=1; i<=5; ++i) {
            QStringList boxes;
            const auto box=[&](double from, double to, const char *area) {
                boxes << QString("drawbox=%1:color=white:t=fill:enable=gte(t\\,%2)*lt(t\\,%3)").arg(area).arg(from-.02).arg(to-.02);
            };
            const char *scenes[]{"x=0:y=0:w=64:h=32","x=0:y=32:w=64:h=32","x=16:y=0:w=32:h=64","x=0:y=16:w=64:h=32","x=16:y=16:w=32:h=32"};
            const double from=begins(i), to=from+(i<3 ? 33.6 : 72.4);
            box(20,from-.6,scenes[i-1]);
            box(from-.6,from,scenes[i%5]);
            box(from,to,"x=0:y=0:w=32:h=64");
            box(to,to+.6,scenes[(i+1)%5]);
            box(to+.6,200,scenes[i-1]);
            all << name(i);
            CHECK(execute("ffmpeg",{"-nostdin","-loglevel","error","-f","lavfi","-i","color=black:s=64x64:r=25:d=300",
                "-vf",boxes.join(','),"-c:v","mpeg2video",dir.filePath(name(i))})==0);
            Words words;
            for (int j=0; j<2400; ++j) words << random.generate();
            const int place=qRound((from+.3-midpoint)/step);
            for (int j=0; j<(i<3 ? 268 : 578); ++j) words[place+j] = opening[j] ^ (i<3 || j>=80 ? 0u : 0x1fu << 5*(i-3));
            CHECK(!keep(folder,name(i),words,300).isEmpty());
        }
        const auto found=analyze(dir.filePath(name(3)),{1,0,1,""},300,all,folder,generation,1);
        for (const auto &s : found) qInfo() << "Cuts" << s.span << s.startCut << s.endCut << "from" << begins(3);
        CHECK(found.size()==1 && found[0].startCut && found[0].endCut);
        CHECK(qAbs(found[0].span.first-begins(3))<.001 && qAbs(found[0].span.second-begins(3)-72.4)<.001);
    }
    // Saved by 1.13.0, with edges that the picture hadn't decided. They still have the time from the sound, and get one more
    // look with the rules of today.
    {
        const auto name=[](int i) { return QString("Again S01E0%1.mkv").arg(i); };
        const auto begins=[](int i) { return 50.+2*i; };
        auto folder=dir.filePath("again-cache");
        Words opening;
        for (int i=0; i<578; ++i) opening << random.generate();
        QStringList all;
        QHash<int,Words> sounds;
        // The picture of the last one goes on after the opening, so it can't show where that ends. All share another one from
        // 165 to 190 seconds.
        for (int i : {1,2,3,4,9}) {
            const char *scenes[]{"x=0:y=0:w=64:h=32","x=0:y=32:w=64:h=32","x=16:y=0:w=32:h=64","x=0:y=16:w=64:h=32","x=16:y=16:w=32:h=32"};
            const auto box=[](double from, double to, const char *area) {
                return QString("drawbox=%1:color=white:t=fill:enable=gte(t\\,%2)*lt(t\\,%3)").arg(area).arg(from-.02).arg(to-.02);
            };
            const double from=begins(i), to=i==9 ? 165 : from+72.4;
            all << name(i);
            CHECK(execute("ffmpeg",{"-nostdin","-loglevel","error","-f","lavfi","-i","color=black:s=64x64:r=25:d=200","-vf",
                QStringList{box(0,from,scenes[i%5]),box(from,to,"x=0:y=0:w=32:h=64"),box(to,165,scenes[(i+1)%5]),
                            box(165,190,"x=32:y=0:w=32:h=64"),box(190,200,scenes[(i+2)%5])}.join(','),
                "-c:v","mpeg2video",dir.filePath(name(i))})==0);
            Words words;
            for (int j=0; j<1600; ++j) words << random.generate();
            const int at=qRound((from+.3-midpoint)/step);
            for (int j=0; j<578; ++j) words[at+j]=opening[j];
            CHECK(!keep(folder,name(i),words,200).isEmpty());
            sounds[i]=words;
        }
        QList<QList<Segment>> reports;
        std::function<void()> meanwhile;
        const auto play=[&](int i=3) {
            reports.clear();
            return analyze(dir.filePath(name(i)),{1,0,1,""},200,all,folder,generation,1,0,[&](const QList<Segment> &found, bool settled) {
                reports << found;
                if (settled && meanwhile) meanwhile();
            });
        };
        // What is saved about the opening of an episode, after a change.
        const auto saved=[&](const std::function<void(Place &)> &change={}, int i=3) {
            const auto own=Recording::fromFile(dir.filePath(name(i)),{1,0,1,""},200);
            Library library(folder,episodeOf(own.path,{}));
            Place place;
            for (auto &theme : library.themes)
                for (auto &member : theme.members) if (member.source.sameFile(own)) {
                    if (change) { change(member.places.first()); library.save(theme); }
                    place=member.places.first();
                }
            return place;
        };
        // 1.13.0 didn't save any rules.
        const auto older=[&](bool start, bool end, int i=3) {
            saved([&](Place &p) { if (start) p.exact.first=p.span.first; if (end) p.exact.second=p.span.second; },i);
            for (const auto &item : QDir(folder).entryInfoList({"*.theme"})) {
                QFile file(item.filePath());
                if (!file.open(QIODevice::ReadOnly)) return false;
                auto text=QString::fromUtf8(file.readAll());
                file.close();
                static const QRegularExpression rules("\"rules\":\\d+,");
                if (!text.contains(rules) || !file.open(QIODevice::WriteOnly|QIODevice::Truncate) || file.write(text.remove(rules).toUtf8())<0) return false;
            }
            return !saved({},i).rules;
        };
        const Span cuts{begins(3),begins(3)+72.4};
        const auto near=[](Span a, Span b) { return qAbs(a.first-b.first)<.001 && qAbs(a.second-b.second)<.001; };
        const auto is=[&](const QList<Segment> &found, Span span, bool start=true, bool end=true) {
            const bool ok=found.size()==1 && near(found[0].span,span) && found[0].startCut==start && found[0].endCut==end;
            if (!ok) for (const auto &s : found) qCritical() << "Again" << s.span << s.startCut << s.endCut << "instead of" << span;
            return ok;
        };
        CHECK(is(play(),cuts) && saved().rules==edgeRules);
        const auto sound=saved().span;
        CHECK(!near(sound,cuts) && qAbs(sound.first-cuts.first)<1 && qAbs(sound.second-cuts.second)<1);
        const auto view=[&](int i) {
            const auto path=QDir(folder).canonicalPath();
            return QDir(path).filePath(QCryptographicHash::hash(QFileInfo(dir.path()).canonicalFilePath().toUtf8()+'/'+name(i).toUtf8(),QCryptographicHash::Sha256).toHex().left(24)+".views");
        };
        // The picture doesn't show where this one ends.
        const auto unclear=[&] { return play(9).size()==1 && reports.last()[0].startCut && !reports.last()[0].endCut; };
        CHECK(unclear());
        for (int i : {1,2,3,4,9}) CHECK(QFile::exists(view(i)));
        // Both edges, and the files of the others are gone. Until it's done, the saved times count.
        for (int i : {1,2,4,9}) CHECK(QFile::rename(dir.filePath(name(i)),dir.filePath("away "+name(i))));
        CHECK(older(true,true) && is(play(),cuts) && is(reports.first(),sound,false,false) && saved().rules==edgeRules);
        // An edge that the picture had decided stays, whatever it would be today.
        const Span decided{cuts.first+.1,cuts.second};
        saved([&](Place &p) { p.exact.first=decided.first; });
        CHECK(older(false,true) && is(play(),decided) && near(saved().exact,decided));
        saved([&](Place &p) { p.exact=cuts; });
        CHECK(older(false,false) && is(play(),cuts) && !saved().rules);
        // It happens once for each version of the rules. A later version of Player has checked more.
        for (int rules : {edgeRules,edgeRules+1}) {
            saved([&](Place &p) { p.exact=sound; p.rules=rules; });
            CHECK(is(play(),sound,false,false) && saved().rules==rules);
        }
        // With the pictures of fewer episodes, it waits. That reads no video, neither its own nor one that is there again.
        for (int i : {1,2,4,9}) CHECK(QFile::rename(dir.filePath("away "+name(i)),dir.filePath(name(i))));
        const auto gone=[&](const QString &file) { return QFile::rename(file,file+".gone"); };
        const auto back=[&](const QString &file) { return (!QFile::exists(file) || QFile::remove(file)) && QFile::rename(file+".gone",file); };
        CHECK(gone(view(1)) && gone(view(3)) && gone(view(9)) && older(true,true));
        CHECK(is(play(),sound,false,false) && !saved().rules && !QFile::exists(view(1)) && !QFile::exists(view(3)));
        // It doesn't count as less to compare only because their fingerprints are gone too.
        const auto prints=QDir(folder).entryList({"*.1-*.print","*.9-*.print"});
        CHECK(prints.size()==2);
        for (const auto &print : prints) CHECK(gone(QDir(folder).filePath(print)));
        CHECK(is(play(),sound,false,false) && !saved().rules && !QFile::exists(view(3)));
        for (const auto &print : prints) CHECK(back(QDir(folder).filePath(print)));
        CHECK(back(view(1)) && back(view(9)) && is(play(),cuts) && QFile::exists(view(3)) && back(view(3)));
        // With enough pictures for the check, it doesn't read that of a nearer episode either.
        CHECK(gone(view(1)) && older(true,true) && is(play(),cuts) && !QFile::exists(view(1)) && back(view(1)));
        // The file goes away, or another one is opened, before it's done. Nothing is saved, and the next time counts.
        CHECK(older(true,true));
        meanwhile=[&] { QFile::rename(dir.filePath(name(3)),dir.filePath("away "+name(3))); };
        CHECK(is(play(),sound,false,false));
        CHECK(QFile::rename(dir.filePath("away "+name(3)),dir.filePath(name(3))) && !saved().rules && near(saved().exact,sound));
        meanwhile=[&] { generation=2; };
        CHECK(play().isEmpty() && !saved().rules && near(saved().exact,sound));
        meanwhile={};
        generation=1;
        CHECK(is(play(),cuts) && saved().rules==edgeRules);
        // A second Player that runs at the same time still has the old data and saves that. Then it gets another look.
        CHECK(older(true,true));
        Library second(folder,episodeOf(dir.filePath(name(3)),{}));
        CHECK(is(play(),cuts) && second.themes.size()==1);
        second.save(second.themes.first());
        CHECK(near(saved().exact,sound) && !saved().rules && is(play(),cuts) && saved().rules==edgeRules);
        // The picture doesn't show it today either. That was the one more look.
        CHECK(older(false,false,9) && unclear() && saved({},9).rules==edgeRules);
        // A new segment is compared first, although it comes later in the episode.
        CHECK(older(true,true));
        const auto before=sounds;
        const auto themes=QDir(folder).entryList({"*.theme"});
        Words closing;
        for (int j=0; j<198; ++j) closing << random.generate();
        for (int i : {1,2,3,4,9}) {
            for (int j=0; j<198; ++j) sounds[i][qRound((165.3-midpoint)/step)+j]=closing[j];
            CHECK(!keep(folder,name(i),sounds[i],200).isEmpty());
        }
        const auto both=play();
        CHECK(both.size()==2 && near(both[0].span,cuts) && near(both[1].span,{165,190}));
        const auto first=std::find_if(reports.cbegin(),reports.cend(),[](const QList<Segment> &found) { return found.size()==2 && found[1].endCut; });
        CHECK(first!=reports.cend() && near(first->first().span,sound));
        for (int i : {1,2,3,4,9}) CHECK(!keep(folder,name(i),before[i],200).isEmpty());
        for (const auto &file : QDir(folder).entryList({"*.theme"})) if (!themes.contains(file)) CHECK(QFile::remove(QDir(folder).filePath(file)));
        // The others have another picture here now. Then its own cut alone doesn't move it.
        CHECK(older(true,true));
        for (int i : {1,2,4,9}) {
            QFile file(view(i));
            CHECK(file.open(QIODevice::ReadWrite));
            auto object=QJsonDocument::fromJson(file.readAll()).object();
            QJsonArray turned;
            for (const auto &item : object["views"].toArray()) {
                auto one=item.toObject();
                auto frames=QByteArray::fromBase64(one["frames"].toString().toLatin1());
                for (char &c : frames) c=char(255-uchar(c));
                one["frames"]=QString::fromLatin1(frames.toBase64());
                turned.append(one);
            }
            object["views"]=turned;
            CHECK(file.resize(0) && file.seek(0) && file.write(QJsonDocument(object).toJson(QJsonDocument::Compact))>0);
        }
        CHECK(is(play(),sound,false,false) && saved().rules==edgeRules);
        // Only two others, and a copy of one of them under another number. The copy was never compared, so nothing is missing.
        folder=dir.filePath("again-copies");
        all={name(1),name(2),name(3),name(8)};
        CHECK(QFile::copy(dir.filePath(name(2)),dir.filePath(name(8))));
        sounds[8]=sounds[2]=before[2];
        sounds[8][0]^=1;
        for (int i : {1,2,3,8}) CHECK(!keep(folder,name(i),i==8 ? sounds[8] : before[i],200).isEmpty());
        CHECK(is(play(),cuts) && !QFile::exists(view(8)));
        CHECK(older(true,true) && is(play(),cuts) && saved().rules==edgeRules);
    }
    // One channel is the inverse of the other, which mono silences. Its fingerprint still matches
    // the theme that the other episodes taught.
    CHECK(execute("ffmpeg",{"-nostdin","-loglevel","error","-i",dir.filePath(names[1]),
        "-af","pan=stereo|c0=c0|c1=-1*c0","-c:a","flac",dir.filePath("Series S01E12.mka")})==0);
    CHECK(check(analyze(dir.filePath("Series S01E12.mka"),{0,0,1,""},seconds,{},lateCache,generation,1),1));
    // Filter support straddles the cuts. If either pair is too noisy,
    // a third independent recording must establish the theme.
    test(1,{},cache);
    CHECK(check(test(2,{},cache),2));
    const auto saved=[&] { return Library(cache,episodeOf(dir.filePath(names[0]),{})); };
    CHECK(!saved().themes.isEmpty() && saved().prints.size()==3);
    for (int i=0; i<3; ++i) CHECK(QFile::remove(dir.filePath(names[i])));
    CHECK(check(test(3,{},cache),3));
    CHECK(check(test(3,{},cache),3));
    CHECK(saved().themes.first().members.size()==4);
    // A release sped up by 2% with its pitch kept still meets the learned theme.
    const auto faster=dir.filePath("Series S01E05.wav");
    CHECK(execute("ffmpeg",{"-nostdin","-loglevel","error","-i",dir.filePath(names[3]),
        "-af","atempo=1.02","-c:a","pcm_s16le",faster})==0);
    const auto sped=analyze(faster,{0,0,1,""},seconds/1.02,{},cache,generation,1);
    qInfo() << "Faster" << openingOf(sped) << endingOf(sped);
    CHECK(qAbs(openingOf(sped).first-45.5/1.02)<2 && qAbs(openingOf(sped).second-77.3/1.02)<2);
    CHECK(qAbs(endingOf(sped).first-340.5/1.02)<2 && qAbs(endingOf(sped).second-388.1/1.02)<2);
    CHECK(trim(cache,1000000)>0);
    CHECK(!trim(cache,0) && saved().themes.isEmpty() && saved().prints.isEmpty());
    generation = 2;
    CHECK(!openingOf(test(3,{},cache)).second && !trim(cache,1000000));
    return 0;
}
