#include "SegmentSearch.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QSettings>
#include <QTemporaryDir>
#ifndef Q_OS_WIN
#include <csignal>
#include <sys/resource.h>
#endif
using namespace EpisodeAudio;

#define CHECK(x) do { if (!(x)) { qCritical("Failed at %d: %s",__LINE__,#x); return 1; } } while(false)

// Fingerprints without any sound behind them: random words, with pieces that several episodes share.
constexpr double duration = 1200;
static QRandomGenerator rng(389);
static Words noise(int size) {
    Words words;
    for (int i = 0; i < size; ++i) words << rng.generate();
    return words;
}
static int word(double time) { return qRound((time-midpoint)/step); }
struct Piece { Words words; double time; quint32 change = 0; };

static Print episode(const QString &path, const QList<Piece> &pieces, double seconds = duration) {
    auto words = noise(int((seconds-2*midpoint)/step));
    for (const auto &p : pieces)
        for (int i = 0; i < p.words.size(); ++i) words[word(p.time)+i] = p.words[i]^p.change;
    Print print{{path,1,1,{0,0,1,""},seconds,episodeOf(path,{}),{},{},0},{{words,0,true}},true,{}};
    print.source.hash = soundOf(print.parts);
    return print;
}
static Print numbered(int number, const QList<Piece> &pieces) {
    return episode(QString("/shows/Show S01E%1.mkv").arg(number,2,10,QChar('0')),pieces);
}

// Opens an episode with only what is saved, as Player does when the others aren't on this computer.
static QList<Segment> open(const QString &cache, Print print, bool *undecided = nullptr) {
    Library library(cache,print.source.episode);
    for (const auto &p : std::as_const(library.prints)) if (p.source.sameFile(print.source)) print = p;
    library.save(print);
    Search search(library,print,[] { return false; });
    library.add(print);
    search.recognize();
    search.compareSaved();
    library.save(print);
    if (undecided) *undecided = search.undecided();
    QList<Segment> segments;
    for (const auto &f : search.segments(true)) segments.append({f.span,kindOf(f.span,print.source.duration)});
    return segments;
}
static bool shows(const QList<Segment> &found, const QList<QPair<double,double>> &expected) {
    bool same = found.size() == expected.size();
    for (int i = 0; same && i < found.size(); ++i)
        same = qAbs(found[i].span.first-expected[i].first) < 1 && qAbs(found[i].span.second-expected[i].second) < 1;
    if (!same) {
        qCritical() << "Instead of" << expected;
        for (const auto &s : found) qCritical() << "  found" << s.span;
    }
    return same;
}

static int breaks(const QDir &dir) {
    const auto cache = dir.filePath("breaks");
    // A 12-second card, each time somewhere else in the middle, and a 40-second replay of the previous episode.
    const auto card = noise(97), replay = noise(323);
    CHECK(shows(open(cache,numbered(1,{{card,500},{replay,700}})),{}));
    CHECK(shows(open(cache,numbered(2,{{card,620},{replay,800}})),{}));
    const auto third = open(cache,numbered(3,{{card,560}}));
    CHECK(shows(third,{{560,572}}) && third[0].kind == Kind::Break);
    // The first two get theirs when they are opened again. A replay is never enough.
    CHECK(shows(open(cache,numbered(1,{{card,500},{replay,700}})),{{500,512}}));
    CHECK(shows(open(cache,numbered(2,{{card,620},{replay,800}})),{{620,632}}));
    // Two cards in one episode.
    CHECK(shows(open(cache,numbered(4,{{card,400},{card,800}})),{{400,412},{800,812}}));
    // The same music with speech over it isn't the card, and neither is a card in a file without a number.
    CHECK(shows(open(cache,numbered(5,{{card,560,0x1f}})),{}));
    CHECK(shows(open(cache,episode("/shows/Extra.mkv",{{card,560}})),{}));
    // Both cards of one episode are the same segment, not two.
    const auto twice = dir.filePath("twice");
    CHECK(open(twice,numbered(1,{{card,400},{card,800}})).isEmpty() && open(twice,numbered(2,{{card,500}})).isEmpty());
    CHECK(QDir(twice).entryList({"*.theme"}).size() == 1);
    // A dub isn't another episode, and the scenes without speech that it shares are no segments. Nor is a copy
    // of an episode under another number.
    const auto scene = noise(323);
    const auto original = numbered(1,{{card,500},{scene,700}});
    const auto dub = episode("/shows/Show S01E01 dub.mkv",{{card,500},{scene,700}});
    const auto renamed = episode("/shows/Show S01E09.mkv",{{original.parts.first().words,midpoint,1}});
    for (const auto &other : {dub,renamed}) {
        const auto copies = dir.filePath(QFileInfo(other.source.path).completeBaseName());
        CHECK(open(copies,original).isEmpty() && open(copies,other).isEmpty() && QDir(copies).entryList({"*.theme"}).isEmpty());
        CHECK(shows(open(copies,numbered(2,{{card,620}})),{}));
        CHECK(shows(open(copies,numbered(3,{{card,620}})),{{620,632}}));
    }
    return 0;
}

// The same episode from another encoder. A dub keeps only what is in music, and a tenth of the rest.
static Print again(const Print &original, const QString &path, Span music = {0,duration}) {
    auto print = original;
    auto &words = print.parts.first().words;
    for (int i = 0; i < words.size(); ++i) {
        const double time = print.parts.first().time(i);
        if ((time >= music.first && time <= music.second) || i%60 < 6) words[i] ^= 1u<<rng.bounded(32);
        else words[i] = rng.generate();
    }
    print.source.path = path;
    print.source.episode = episodeOf(path,{});
    print.source.hash = soundOf(print.parts);
    return print;
}

static int copies(const QDir &dir) {
    // Only what is next to an episode was read before it. Then each one is opened.
    int folder = 0;
    QString cache;
    const auto opened = [&](const QList<Print> &prints) {
        cache = dir.filePath(QString("copies%1").arg(++folder));
        for (const auto &print : prints) Library(cache,print.source.episode).save(print);
        QList<QList<Segment>> found;
        for (int i = 0; i < 2*prints.size(); ++i) found.append(open(cache,prints[i%prints.size()]));
        return found;
    };
    const auto none = [](const QList<QList<Segment>> &all) { return std::all_of(all.cbegin(),all.cend(),[](const auto &found) { return found.isEmpty(); }); };
    const auto scene = noise(350), card = noise(97), credits = noise(727);
    const Span whole{0,duration};
    // Two episodes share a scene in the middle. A copy or a dub of one of them isn't a third one, without numbers or
    // under another number. A real third one is, next to those too.
    for (const auto &names : {QStringList{"/films/One.mkv","/films/Two.mkv","/films/Copy.mkv","/films/Three.mkv"},
                              QStringList{"/shows/Show S01E01.mkv","/shows/Show S01E02.mkv","/shows/Show S01E09.mkv","/shows/Show S01E03.mkv"}}) {
        const auto one = episode(names[0],{{scene,600}}), two = episode(names[1],{{scene,620}}), three = episode(names[3],{{scene,610}});
        for (const auto &music : {whole,Span{615,670}}) {
            const auto copy = again(two,names[2],music);
            CHECK(sameEpisode(two,copy) && sameEpisode(copy,two) && !sameEpisode(one,two) && !sameEpisode(one,copy));
            CHECK(none(opened({one,two,copy})) && none(opened({copy,two,one})));
            // The three don't make it known well enough to find it in worse sound either.
            const auto rough = episode(names[3],{{scene,610,0x3f}});
            CHECK(open(cache,rough).isEmpty());
            const auto all = opened({one,copy,two,three});
            for (int i = 0; i < 4; ++i) {
                const double at = QList<double>{600,620,620,610}[i];
                CHECK(shows(all[4+i],{{at,at+scene.size()*step}}));
            }
            CHECK(open(cache,rough).size() == 1);
            // At the start, one other episode is enough, but not a copy of the same one.
            const auto start = episode(names[0],{{scene,60}});
            CHECK(none(opened({start,again(start,names[2],music.first ? Span{55,110} : whole)})) && QDir(cache).entryList({"*.theme"}).isEmpty());
            // Nor does a copy settle where an ending starts.
            const auto end = episode(names[1],{{scene,1000}});
            opened({episode(names[0],{{scene,1010}}),end,again(end,names[2],music.first ? Span{995,1050} : whole)});
            bool more = false;
            CHECK(open(cache,end,&more).size() == 1 && more);
        }
    }
    // Nor does a copy under another number count twice for a card or against it.
    const auto first = numbered(1,{{card,500}}), second = numbered(2,{{card,560}}), third = numbered(3,{{card,620}}), fourth = numbered(4,{}), fifth = numbered(5,{});
    CHECK(none(opened({first,second,again(second,"/shows/Show S01E09.mkv")})));
    const auto half = opened({first,second,third,fourth,fifth,again(fourth,"/shows/Show S01E09.mkv")});
    CHECK(shows(half[2],{{620,632}}) && shows(half[8],{{620,632}}));
    // Not before it's looked for in there either.
    opened({first,second,third});
    Library library(cache,third.source.episode);
    for (const auto &print : {fourth,fifth,again(fourth,"/shows/Show S01E09.mkv")}) library.add(print);
    auto subject = third;
    CHECK(Search(library,subject,[] { return false; }).segments(true).size() == 1);

    // The only other film with this ending is the last one of the folder. The copies and dubs before it are four films, not
    // twelve, so they don't use up the ten that are compared. Another ending is only in a film whose dub is compared first.
    const auto alone = episode("/films/One.mkv",{{credits,1000}});
    const auto ending = noise(727);
    cache = dir.filePath("copies-many");
    const Library many(cache,alone.source.episode);
    many.save(episode("/films/Two.mkv",{{credits,1010}}));
    for (const auto &file : QDir(cache).entryInfoList({"*.print"},QDir::Files)) {
        QFile old(file.filePath());
        CHECK(old.open(QIODevice::ReadWrite) && old.setFileTime(QDateTime::currentDateTimeUtc().addSecs(-100),QFileDevice::FileModificationTime));
    }
    for (int i = 0; i < 4; ++i) {
        const auto film = episode(QString("/films/Film %1.mkv").arg(QChar('A'+i)),{{i ? noise(727) : ending,1010}});
        many.save(film);
        many.save(again(film,film.source.path+" copy.mkv"));
        many.save(again(film,film.source.path+" dub.mkv",{0,0}));
    }
    CHECK(shows(open(cache,alone),{{1000,1000+727*step}}));
    CHECK(shows(open(cache,episode("/films/Three.mkv",{{ending,1000}})),{{1000,1000+727*step}}));

    // A copy can start a few seconds later.
    auto later = again(second,"/films/Later.mkv");
    later.parts.first().words = noise(40)+later.parts.first().words;
    later.source.hash = soundOf(later.parts);
    CHECK(sameEpisode(second,later) && sameEpisode(later,second));

    // Two episodes that share an opening, a long recap and an ending are still two, and so are two with a lot of silence
    // at the same times, two short ones, and two with nothing in common.
    const auto song = noise(727), recap = noise(1600);
    const auto much = [&](const QString &path) { return episode(path,{{song,20},{recap,120},{credits,1100}}); };
    CHECK(!sameEpisode(much("/films/One.mkv"),much("/films/Two.mkv")));
    const Words silence(700,627964279);
    const auto quiet = [&](const QString &path) {
        QList<Piece> pieces;
        for (int i = 0; i < 12; ++i) pieces.append({silence,5.+100*i});
        return episode(path,pieces);
    };
    CHECK(!sameEpisode(quiet("/films/One.mkv"),quiet("/films/Two.mkv")));
    for (const double seconds : {100.,150.,300.})
        for (int i = 0; i < 50; ++i) CHECK(!sameEpisode(episode("/films/One.mkv",{},seconds),episode("/films/Two.mkv",{},seconds)));
    // A number says enough for a copy whose sound no longer lines up, because a part of it was cut out.
    const auto cut = [&](const QString &path) {
        auto print = again(second,path);
        print.parts.first().words.remove(5000,161);
        print.source.duration -= 161*step;
        print.source.hash = soundOf(print.parts);
        return print;
    };
    CHECK(sameEpisode(second,cut("/shows/Show S01E02 dub.mkv")) && !sameEpisode(second,cut("/shows/Show S01E09.mkv")));
    // The same number in another season, a special or another show is another episode.
    for (const auto &other : {"Show S02E01","Show S2 - 01","Show 2 - 01","Show S00E01","Show OVA - 01","Other S01E01"})
        CHECK(!sameEpisode(first,episode(QString("/shows/%1.mkv").arg(other),{})));
    return 0;
}

// A short segment shows while other episodes are still being read, once they can't take it away again.
static int waiting(const QDir &dir) {
    const auto cache = dir.filePath("waiting");
    const auto card = noise(97);
    for (int i = 1; i <= 2; ++i) open(cache,numbered(i,{{card,500}}));
    auto third = numbered(3,{{card,560}});
    Library library(cache,third.source.episode);
    Search search(library,third,[] { return false; });
    library.add(third);
    search.recognize();
    search.compareSaved();
    const auto shown = [&](const QList<int> &unread) {
        QList<Episode> episodes;
        for (int i : unread) episodes.append(numbered(i,{}).source.episode);
        search.expect(episodes);
        return search.segments(true).size() == 1;
    };
    // Two have it, so with two that don't, it's still half of them.
    CHECK(shown({}) && shown({4,5}) && !shown({4,5,6}));
    for (int i : {4,5}) library.add(numbered(i,{}));
    search.recognize();
    // Saved episodes that weren't compared with it yet count the same way.
    CHECK(shown({}) && !shown({6}));
    library.save(third);
    for (int i : {4,5,6}) library.save(numbered(i,{}));
    Library later(cache,third.source.episode);
    Search again(later,third,[] { return false; });
    CHECK(again.segments(true).isEmpty());
    return 0;
}

static int replays(const QDir &dir) {
    // A scene of 40 seconds that only two episodes have.
    const auto scene = noise(323);
    const auto second = [&](const char *name, double first, double again, quint32 change = 0) {
        const auto cache = dir.filePath(name);
        open(cache,numbered(1,{{scene,first}}));
        return open(cache,numbered(2,{{scene,again,change}}));
    };
    // The end of one episode at the start of the next, and a scene from the middle.
    CHECK(second("cliffhanger",1100,20).isEmpty() && second("flashback",500,520).isEmpty());
    // The same start of the story, but with a voice or music over it.
    CHECK(second("recap",20,40,7).isEmpty());
    // An exact copy in the same part of both looks like an intro or outro that only these two have. #389 decided
    // that one other episode is enough for those, so this is the rule and not an accident.
    CHECK(shows(second("copied",20,40),{{40,40+323*step}}) && shows(second("copied-end",1000,1020),{{1020,1020+323*step}}));
    // Under 28 seconds, it always takes a third.
    CHECK(open(dir.filePath("copied-short"),numbered(1,{{scene.mid(0,210),20}})).isEmpty());
    CHECK(open(dir.filePath("copied-short"),numbered(2,{{scene.mid(0,210),40}})).isEmpty());
    return 0;
}

static int edges(const QDir &dir) {
    // Two episodes share 9 clean seconds of music before their endings. It counted as part of
    // the ending, and the button came up over the last scene.
    const auto credits = noise(800), ending = credits.mid(73);
    const double later = 73*step;
    const auto cache = dir.filePath("edges");
    CHECK(shows(open(cache,numbered(1,{{credits,1000}})),{}));
    CHECK(open(cache,numbered(2,{{credits,1000}})).size() == 1);
    for (int i = 3; i <= 5; ++i) CHECK(shows(open(cache,numbered(i,{{ending,1000.+i}})),{{1000.+i,1000+i+727*step}}));
    CHECK(shows(open(cache,numbered(1,{{credits,1000}})),{{1000+later,1000+800*step}}));
    bool more = true;
    CHECK(shows(open(cache,numbered(2,{{credits,1000}}),&more),{{1000+later,1000+800*step}}) && !more);
    // One episode that cuts its ending short doesn't cut it for the others.
    CHECK(shows(open(cache,numbered(6,{{ending.mid(0,660),1006}})),{{1006,1006+660*step}}));
    CHECK(shows(open(cache,numbered(4,{{ending,1004}})),{{1004,1004+727*step}}));
    CHECK(shows(open(cache,numbered(7,{{ending,1007}})),{{1007,1007+727*step}}));
    // Nor do the two audio tracks of that episode.
    auto second = numbered(6,{{ending.mid(0,660),1006}});
    second.source.track = {1,1,2,"spa"};
    CHECK(shows(open(cache,second),{{1006,1006+660*step}}));
    CHECK(shows(open(cache,numbered(4,{{ending,1004}})),{{1004,1004+727*step}}));
    // Some episodes have a 10-second sponsor card after their opening, and it's skipped with it. Three that
    // share a scene there, of eleven, are too few.
    const auto opened = dir.filePath("opened");
    // The card can have a different voice in each.
    const auto song = noise(727), card = noise(81), scene = noise(81);
    const auto start = [&](int number, const Words &after) {
        auto pieces = QList<Piece>{{song,60.+number}};
        if (!after.isEmpty()) pieces.append({after,60+number+727*step,number == 2 ? 0x1fu : 0u});
        return numbered(number,pieces);
    };
    for (int i = 1; i <= 8; ++i) open(opened,start(i,i <= 3 ? card : Words{}));
    CHECK(shows(open(opened,start(2,card)),{{62,62+808*step}}) && shows(open(opened,start(6,{})),{{66,66+727*step}}));
    for (int i = 9; i <= 11; ++i) open(opened,start(i,scene));
    CHECK(shows(open(opened,start(9,scene)),{{69,69+727*step}}));
    // And two that share one always are, once two others have the opening without it.
    const auto early = dir.filePath("early");
    for (int i = 1; i <= 3; ++i) open(early,start(i,i == 3 ? scene : Words{}));
    CHECK(shows(open(early,start(4,scene)),{{64,64+727*step}}));
    return 0;
}

static int pieces(const QDir &dir) {
    // An opening of 71 seconds that starts with 33 seconds of logos. All five episodes have the logos, and only the last
    // three have the rest. Those are too far apart in the first 5 seconds to match each other there, but not the first
    // two. So the longest find starts after 5 seconds, and another one has the logos as a whole.
    const auto logos = noise(268), rest = noise(310);
    const quint32 changes[]{0,0,0x1f,0x3e0,0x7c00};
    const auto start = [&](int number, double at) {
        auto pieces = QList<Piece>{{logos.mid(0,40),at,changes[number-1]},{logos.mid(40),at+40*step}};
        if (number > 2) pieces.append({rest,at+268*step});
        return numbered(number,pieces);
    };
    for (const double at : {midpoint,60.}) {
        const auto cache = dir.filePath(QString("pieces%1").arg(int(at)));
        for (int i = 1; i <= 5; ++i) open(cache,start(i,at));
        for (int i = 3; i <= 5; ++i) CHECK(shows(open(cache,start(i,at)),{{at,at+578*step}}));
        for (int i = 1; i <= 2; ++i) CHECK(shows(open(cache,start(i,at)),{{at,at+268*step}}));
    }
    // The sixth has the third's opening from its start, but not closely enough for two episodes to show that. Another one
    // could still make it longer, so it's worth reading more. It doesn't matter that the start is known already.
    const auto cache = dir.filePath("pieces1");
    bool more = true;
    CHECK(shows(open(cache,start(3,midpoint),&more),{{midpoint,midpoint+578*step}}) && !more);
    const quint32 apart = 0x700000;
    open(cache,numbered(6,{{logos.mid(0,40),midpoint,changes[2]^apart},{logos.mid(40),midpoint+40*step,apart},{rest,midpoint+268*step,apart}}));
    CHECK(shows(open(cache,start(3,midpoint),&more),{{midpoint,midpoint+578*step}}) && more);
    // Only the start works like this. An ending whose last part another find has keeps its end.
    const auto finish = [&](int number) {
        auto pieces = QList<Piece>{{logos.mid(0,228),1000+310*step},{logos.mid(228),1000+538*step,changes[number-1]}};
        if (number > 2) pieces.append({rest,1000});
        return numbered(number,pieces);
    };
    const auto ending = dir.filePath("pieces-ending");
    for (int i = 1; i <= 5; ++i) open(ending,finish(i));
    for (int i = 3; i <= 5; ++i) CHECK(shows(open(ending,finish(i)),{{1000,1000+538*step}}));

    // Nine episodes have an opening. Three of them have the same scene after it, and four the same one before it. That
    // one is in more episodes than the longest find, but not in most of those with the opening, so it stays out.
    const auto song = noise(480), before = noise(81), after = noise(162);
    const auto scenes = [&](int number) {
        auto pieces = QList<Piece>{{song,60}};
        if (number <= 3) pieces.append({after,60+480*step});
        if (number == 1 || (number >= 4 && number <= 6)) pieces.append({before,60-81*step});
        return numbered(number,pieces);
    };
    const auto few = dir.filePath("pieces-few");
    for (int i = 1; i <= 9; ++i) open(few,scenes(i));
    CHECK(shows(open(few,scenes(1)),{{60,60+642*step}}));
    // Nor is a scene that only two episodes share a part of it, while few episodes are known.
    const auto two = dir.filePath("pieces-two");
    for (int i : {2,4,1}) open(two,scenes(i));
    CHECK(shows(open(two,scenes(1)),{{60,60+642*step}}));

    // Four of six episodes have the same scene before an opening. The end of the opening is too different in those four
    // to match each other, so that find is shorter than the opening. All six have the opening, so it starts without it.
    const auto often = [&](int number) {
        const quint32 change = number <= 4 ? 0x1fu << 5*(number-1) : 0;
        auto pieces = QList<Piece>{{song.mid(0,200),60},{song.mid(200),60+200*step,change}};
        if (number <= 4) pieces.append({before,60-81*step});
        return numbered(number,pieces);
    };
    const auto most = dir.filePath("pieces-most");
    for (int i = 1; i <= 6; ++i) open(most,often(i));
    CHECK(shows(open(most,often(1)),{{60,60+480*step}}));

    // Two segments that follow each other. More episodes have the end of the first and the start of the second than
    // have one of them as a whole. They stay two, with the same times.
    const auto one = noise(323), other = noise(400);
    const auto pair = [&](int number) {
        QList<Piece> pieces;
        if (number <= 3) pieces.append({one,60});
        if (number == 1 || number == 4 || number == 5) pieces.append({other,60+323*step});
        if (number >= 6) pieces.append({one.mid(162),60+162*step}), pieces.append({other.mid(0,162),60+323*step});
        return numbered(number,pieces);
    };
    const auto both = dir.filePath("pieces-both");
    for (int i = 1; i <= 8; ++i) open(both,pair(i));
    CHECK(shows(open(both,pair(1)),{{60,60+323*step},{60+323*step,60+723*step}}));
    return 0;
}

static int otherSound(const QDir &dir) {
    // An opening of 71 seconds that starts with 33 seconds of logos. After those, the first two episodes have other sound
    // than the rest, and match each other closely, but not near-perfectly.
    const auto logos = noise(268), rest = noise(310), other = noise(310);
    constexpr quint32 close = 7;
    const auto whole = [&](int number, const Words &after) {
        return numbered(number,{{logos,20,number == 2 ? close : 0},{after,20+268*step,number == 2 ? close : 0}});
    };
    const QList<QPair<double,double>> all{{20,20+578*step}}, start{{20,20+268*step}};
    const auto cache = dir.filePath("sound");
    for (int i = 1; i <= 3; ++i) open(cache,whole(i,i <= 2 ? other : rest));
    // One more episode doesn't show how long the opening is. Two that share the rest of it do.
    CHECK(shows(open(cache,whole(1,other)),start));
    CHECK(shows(open(cache,whole(4,rest)),{{20,20+578*step}}));
    bool more = false;
    CHECK(shows(open(cache,whole(1,other),&more),all) && more);
    CHECK(shows(open(cache,whole(2,other)),all));
    // Not when somebody dismissed it in the only other episode with that sound, or in one of those two.
    for (const int number : {2,3}) {
        const auto key = "segments/dismissed/"+QCryptographicHash::hash(QString("/shows/Show S01E0%1.mkv:1:1").arg(number).toUtf8(),QCryptographicHash::Sha256).toHex();
        QSettings().setValue(QString(key),1);
        CHECK(shows(open(cache,whole(1,other)),start));
        QSettings().remove(QString(key));
    }
    CHECK(shows(open(cache,whole(1,other)),all));
    // Nor when the others have it in quite another place.
    const auto away = dir.filePath("sound-away");
    const auto moved = [&](int number) { return numbered(number,{{logos,700},{rest,700+268*step}}); };
    for (const auto &print : {whole(1,other),whole(2,other),moved(3),moved(4),whole(5,{})}) open(away,print);
    CHECK(shows(open(away,whole(1,other)),start));
    // An ending works the same way.
    const auto ending = dir.filePath("sound-ending");
    const auto finish = [&](int number) {
        return numbered(number,{{number <= 2 ? other : rest,1000,number == 2 ? close : 0},{logos,1000+310*step,number == 2 ? close : 0}});
    };
    for (int i = 1; i <= 4; ++i) open(ending,finish(i));
    CHECK(shows(open(ending,finish(1)),{{1000,1000+578*step}}));

    // Two episodes that share a scene after an opening look the same. The others stop where the opening does.
    const auto scene = noise(420);
    const auto recap = dir.filePath("sound-recap");
    const auto told = [&](int number) {
        const quint32 change = number == 2 ? close : 0;
        auto pieces = QList<Piece>{{logos,20,change},{rest,20+268*step,change}};
        if (number <= 2) pieces.append({scene,20+578*step,change});
        return numbered(number,pieces);
    };
    for (int i = 1; i <= 4; ++i) open(recap,told(i));
    CHECK(shows(open(recap,told(1)),all) && shows(open(recap,told(2)),all));
    // Nor is a scene right after the logos a part of them, where the others have their opening: it ends later or earlier.
    // The same goes for one right before the end of an ending.
    const auto last = [&](int number, const Words &before) {
        const quint32 change = number == 2 ? close : 0;
        return numbered(number,{{before,1000-before.size()*step,change},{logos,1000,change}});
    };
    for (const int words : {420,200}) {
        const auto part = scene.mid(0,words);
        const auto after = dir.filePath(QString("sound-after%1").arg(words)), before = dir.filePath(QString("sound-before%1").arg(words));
        for (int i = 1; i <= 4; ++i) open(after,whole(i,i <= 2 ? part : rest)), open(before,last(i,i <= 2 ? part : rest));
        CHECK(shows(open(after,whole(1,part)),start));
        CHECK(shows(open(before,last(1,part)),{{1000,1000+268*step}}));
    }
    // A dub isn't another episode. It shares all of its sound with the original.
    const auto dubbed = dir.filePath("sound-dub");
    auto dub = whole(3,rest);
    dub.source.path = "/shows/Show S01E03 dub.mkv";
    dub.parts.first().words.last() ^= 1;
    dub.source.hash = soundOf(dub.parts);
    for (const auto &print : {whole(1,other),whole(2,other),whole(3,rest),dub,whole(4,{})}) open(dubbed,print);
    CHECK(shows(open(dubbed,whole(1,other)),start));
    // The two that share the rest can each be one of an episode's files, and one of them can be a dub of the second
    // episode. It doesn't matter which file was read first.
    const auto file = [&](int number, const QString &name, const Words &after) {
        auto print = whole(number,after);
        print.source.path = QString("/shows/Show S01E0%1 %2.mkv").arg(number).arg(name);
        return print;
    };
    int folder = 0;
    for (const auto &files : {QList<Print>{file(3,"one",{}),file(3,"two",rest),file(4,"one",{}),file(4,"two",rest)},
                              QList<Print>{file(2,"two",rest),file(3,"two",rest)}})
        for (const bool backwards : {false,true}) {
            const auto cache = dir.filePath(QString("sound-files%1").arg(++folder));
            auto order = files+QList<Print>{whole(1,other),whole(2,other)};
            if (backwards) std::reverse(order.begin(),order.end());
            for (const auto &print : std::as_const(order)) open(cache,print);
            CHECK(shows(open(cache,whole(1,other)),all));
        }

    // Only what goes on for much longer needs this. Three episodes have an opening, and two of them end it with a card of
    // 10 seconds. The first has another card, which only the second shares, and that one's opening is too different.
    const auto cards = dir.filePath("sound-cards");
    const auto card = noise(81), another = noise(81);
    const auto closing = [&](int number) {
        const quint32 changes[]{0,0x1f,0x3e0,0x3e0};
        return numbered(number,{{logos,20,changes[number-1]},{number <= 2 ? card : another,20+268*step,number == 2 ? close : 0}});
    };
    for (int i = 1; i <= 4; ++i) open(cards,closing(i));
    CHECK(shows(open(cards,closing(1)),start));
    return 0;
}

static int reach(const QDir &dir) {
    // The only other episode with this ending is 12 numbers away, and ten others are nearer.
    const auto credits = noise(727);
    const auto far = dir.filePath("far");
    for (int i = 1; i <= 12; ++i) open(far,numbered(i,i == 1 ? QList<Piece>{{credits,1000}} : QList<Piece>{}));
    CHECK(shows(open(far,numbered(13,{{credits,1000}})),{{1000,1000+727*step}}));
    // Each pair is compared only once, also when nothing was found.
    open(far,numbered(14,{}));
    const auto saved = Library(far,{"show",1,14}).prints;
    CHECK(saved.size() == 14 && saved.first().source.episode.number == 14 && saved.first().compared.size() == 13);
    // More than 25 numbers away is too far.
    const auto farther = dir.filePath("farther");
    open(farther,numbered(1,{{credits,1000}}));
    for (int i = 17; i <= 26; ++i) open(farther,numbered(i,{}));
    CHECK(open(farther,numbered(27,{{credits,1000}})).isEmpty());
    return 0;
}

static int undecided(const QDir &dir) {
    // The second and third episode share most of an ending. One other episode is enough to show it, but not to
    // settle where it starts, so it's worth reading another. The fourth has all of it, like the third, but not
    // closely enough for one episode to show that. Once the fifth has it too, nothing is left to find out.
    // The scene that both have in the middle doesn't matter.
    const auto cache = dir.filePath("undecided");
    const auto credits = noise(850), most = credits.mid(170,660), scene = noise(323);
    bool more = false;
    CHECK(open(cache,numbered(1,{}),&more).isEmpty() && !more);
    CHECK(open(cache,numbered(2,{{most,1021,1}}),&more).isEmpty() && !more);
    CHECK(open(cache,numbered(3,{{scene,600},{credits,1000}}),&more).size() == 1 && more);
    CHECK(open(cache,numbered(4,{{scene,600},{credits,1000,0x1f}}),&more).size() == 1 && more);
    CHECK(shows(open(cache,numbered(5,{{credits,1000,0x1e}}),&more),{{1000,1000+850*step}}) && !more);
    CHECK(shows(open(cache,numbered(4,{{scene,600},{credits,1000,0x1f}}),&more),{{1000,1000+850*step}}) && !more);
    return 0;
}

static int shortened(const QDir &dir) {
    // Two episodes share 25 seconds in the middle, and a third only the first 14 of them. What all three have is a
    // short segment, with the rules of one: it must match closely, and at least half of the episodes must have it.
    const auto scene = noise(202), start = scene.mid(0,113);
    const auto first = numbered(1,{{scene,500}});
    for (const bool loose : {false,true}) {
        const auto cache = dir.filePath(loose ? "loose" : "shortened");
        CHECK(open(cache,first).isEmpty() && open(cache,numbered(2,{{scene,520}})).isEmpty());
        const auto third = open(cache,numbered(3,{{start,540,loose ? 0x1fu : 0u}}));
        if (loose) CHECK(third.isEmpty() && open(cache,first).isEmpty());
        else CHECK(shows(third,{{540,540+113*step}}) && shows(open(cache,first),{{500,500+113*step}}));
        for (int i = 4; i <= 6; ++i) CHECK(open(cache,numbered(i,{})).isEmpty());
        CHECK(open(cache,first).isEmpty());
    }
    // Titles of 22 seconds. One episode has speech over both edges, so only 19 seconds of them match. They are still
    // the same titles, and don't have to match as closely as a short segment.
    const auto titles = noise(178);
    const auto spoken = dir.filePath("spoken");
    for (int i = 1; i <= 3; ++i) open(spoken,numbered(i,{{titles,100.+i}}));
    CHECK(shows(open(spoken,numbered(4,{{titles.mid(12,154),105,0x1f}})),{{105,105+154*step}}));
    // An episode's own segment never goes on past what it has of it, however long it is in the others.
    const auto cache = dir.filePath("own");
    const auto credits = noise(727);
    for (int i = 1; i <= 4; ++i) open(cache,numbered(i,{{credits,1000}}));
    int number = 10;
    for (const int words : {700,560,330}) {
        const auto cut = open(cache,numbered(number++,{{credits.mid(0,words),1000}}));
        CHECK(cut.size() == 1 && cut[0].span.second < 1000+words*step+1);
    }
    return 0;
}

static qint64 size(const QString &folder, const QString &pattern) {
    qint64 total = 0;
    for (const auto &f : QDir(folder).entryInfoList({pattern},QDir::Files)) total += f.size();
    return total;
}

static int removal(const QDir &dir) {
    // Three episodes share 12 seconds of music. More episodes show that it isn't a card, and the button goes.
    const auto cache = dir.filePath("removal");
    const auto music = noise(97);
    const auto third = numbered(3,{{music,560}});
    CHECK(open(cache,numbered(1,{{music,500}})).isEmpty() && open(cache,numbered(2,{{music,620}})).isEmpty());
    CHECK(shows(open(cache,third),{{560,572}}));
    CHECK(open(cache,numbered(4,{})).isEmpty() && shows(open(cache,third),{{560,572}}));
    for (int i = 5; i <= 6; ++i) CHECK(open(cache,numbered(i,{})).isEmpty());
    CHECK(open(cache,third).isEmpty());
    // Nothing that is removed to save space brings it back. The fingerprints go first, and the themes know enough.
    const auto themes = size(cache,"*.theme");
    const auto room = QDir(cache).entryInfoList({"*.print"},QDir::Files,QDir::Size).first().size();
    CHECK(themes > 0 && themes < room);
    CHECK(trim(cache,room) == themes && size(cache,"*.theme") == themes && size(cache,"*.print") == 0);
    CHECK(open(cache,third).isEmpty() && open(cache,third).isEmpty());
    CHECK(trim(cache,0) == 0 && open(cache,third).isEmpty());
    return 0;
}

static int longFiles(const QDir &dir) {
    // Of a long file, only the first 15 minutes and the last 10 are known. Something that goes on past that
    // has no known end, and what lies between them was never looked for.
    const auto cache = dir.filePath("long");
    const auto song = noise(400), card = noise(97);
    const auto print = [&](int number) {
        auto p = episode(QString("/shows/Long S01E0%1.mkv").arg(number),{{song,870},{card,100.+number}},6000);
        const auto words = p.parts.first().words;
        const int from = word(5400);
        p.parts = {{words.mid(0,word(900)),0,false},{words.mid(from),from*step,true}};
        p.source.hash = soundOf(p.parts);
        return p;
    };
    CHECK(open(cache,print(1)).isEmpty() && open(cache,print(2)).isEmpty());
    CHECK(shows(open(cache,print(3)),{{103,115}}));
    // Another episode of 25 minutes has a card where the long ones weren't read.
    const auto other = noise(97);
    for (int i = 4; i <= 6; ++i) open(cache,episode(QString("/shows/Long S01E0%1.mkv").arg(i),{{other,1000}},1500));
    const auto sixth = episode("/shows/Long S01E06.mkv",{});
    Library library(cache,sixth.source.episode);
    const auto theme = std::find_if(library.themes.cbegin(),library.themes.cend(),[](const Theme &t) { return t.interval.first > 900; });
    CHECK(theme != library.themes.cend() && theme->members.size() == 3 && theme->without.isEmpty());
    return 0;
}

// What 1.11 saved: one file for the start of an episode, one for its end, and the themes.
static QJsonObject oldRecording(const Recording &r, const QByteArray &words) {
    return {{"path",r.path},{"size",r.size},{"modified",r.modified},{"stream",0},{"ordinal",0},{"count",1},{"language",""},
            {"duration",r.duration},{"hash",QString(QCryptographicHash::hash(words,QCryptographicHash::Sha256).toHex())}};
}
static QByteArray bytes(const Words &words) { return {reinterpret_cast<const char *>(words.constData()),words.size()*4}; }
static bool write(const QString &path, const QJsonObject &object, int age) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(QJsonDocument(object).toJson(QJsonDocument::Compact)) > 0 && file.flush() &&
           file.setFileTime(QDateTime::currentDateTimeUtc().addSecs(-age),QFileDevice::FileModificationTime);
}
static QMap<QString,QPair<QByteArray,QDateTime>> contents(const QString &folder) {
    QMap<QString,QPair<QByteArray,QDateTime>> all;
    for (const auto &info : QDir(folder).entryInfoList(QDir::Files)) {
        QFile file(info.filePath());
        if (file.open(QIODevice::ReadOnly)) all.insert(info.fileName(),{file.readAll(),info.lastModified()});
    }
    return all;
}

static int older(const QDir &dir) {
    const auto old = dir.filePath("signatures-v2"), cache = dir.filePath("signatures-v3");
    CHECK(QDir().mkpath(old));
    const auto song = noise(500), credits = noise(600);
    QList<Print> prints;
    for (int i = 1; i <= 5; ++i) prints << numbered(i,{{song,60.+i},{credits,1000.+i}});
    // The first two and an ending of theirs are a theme. The third has only its start saved, and the others nothing.
    const auto saved = [&](const Print &p, bool ending, int age) {
        const int from = ending ? int(600/step) : 0;
        const auto words = p.parts.first().words.mid(from,ending ? -1 : int(900/step));
        auto object = oldRecording(p.source,bytes(words));
        object.insert("words",QString(bytes(words).toBase64()));
        return write(QString("%1/%2-%3.window").arg(old,ending ? "end" : "start").arg(p.source.episode.number),object,age);
    };
    CHECK(saved(prints[0],false,5000) && saved(prints[1],false,4000) && saved(prints[2],false,3000));
    {
        const int from = word(1001)-120;
        const auto words = prints[0].parts.first().words.mid(from,840);
        QJsonArray members;
        for (int i : {0,1}) {
            auto m = oldRecording(prints[i].source,bytes(words));
            m.insert("start",1001.+i);
            m.insert("end",1001.+i+600*step);
            members.append(m);
        }
        CHECK(write(old+"/end-0123.theme",{{"words",QString(bytes(words).toBase64())},{"offset",from*step},{"required",2},{"members",members}},6000));
    }
    CHECK(write(old+"/start-broken.window",{{"words","?"}},100));
    const auto before = contents(old);
    convert(old,cache);
    // Going back to 1.11 finds everything as it was.
    CHECK(contents(old) == before);
    CHECK(QDir(cache).entryList({"*.print"}).size() == 3 && QDir(cache).entryList({"*.theme"}).size() == 1);
    // Old data stays old, so it's the first to go.
    for (const auto &f : QDir(cache).entryInfoList({"*.print","*.theme"},QDir::Files))
        CHECK(f.lastModified().secsTo(QDateTime::currentDateTime()) > 2900);

    // A new episode has its ending from the theme, and its opening from the saved starts, without any other file.
    CHECK(shows(open(cache,prints[4]),{{65,65+500*step},{1005,1005+600*step}}));
    // What an earlier version saved covers only some of the file, so it has to be read again.
    const auto third = Library(cache,prints[2].source.episode).saved(prints[2].source);
    CHECK(third.size() == 1 && !third[0].complete);
    // The unread half of the third doesn't count as an episode without the ending.
    for (const auto &t : Library(cache,prints[4].source.episode).themes)
        if (t.interval.first > 900) CHECK(t.without.isEmpty());

    // Converting again changes nothing, and only new data from 1.11 is added.
    const auto converted = contents(cache);
    convert(old,cache);
    CHECK(contents(cache) == converted && saved(prints[3],false,10));
    convert(old,cache);
    CHECK(QDir(cache).entryList({"*.print"}).size() == 5);

    // Quitting in the middle leaves no record. The rest is converted at the next launch, and what is there stays.
    CHECK(QFile::remove(cache+"/converted.json"));
    for (const auto &f : QDir(cache).entryInfoList({"*-1.1-*.print","*.theme"},QDir::Files)) CHECK(QFile::remove(f.filePath()));
    CHECK(QDir(cache).entryList({"*.print"}).size() == 4 && contents(cache) != converted);
    convert(old,cache);
    CHECK(QDir(cache).entryList({"*.print"}).size() == 5 && !QDir(cache).entryList({"*.theme"}).isEmpty());
#ifndef Q_OS_WIN
    // On a full disk the small record can still fit when the rest doesn't. What is missing counts as not done.
    const auto full = dir.filePath("full");
    rlimit usual;
    CHECK(getrlimit(RLIMIT_FSIZE,&usual) == 0);
    const rlimit small{4096,usual.rlim_max};
    const auto handler = std::signal(SIGXFSZ,SIG_IGN);
    CHECK(setrlimit(RLIMIT_FSIZE,&small) == 0);
    convert(old,full);
    CHECK(setrlimit(RLIMIT_FSIZE,&usual) == 0);
    std::signal(SIGXFSZ,handler);
    CHECK(QDir(full).entryList({"converted.json"}).size() == 1 && QDir(full).entryList({"*.print","*.theme"}).isEmpty());
    convert(old,full);
    CHECK(QDir(full).entryList({"*.print"}).size() == 4 && QDir(full).entryList({"*.theme"}).size() == 1);
#endif

    // When space runs out, the old copies go before anything else.
    const auto used = size(cache,"*.theme")+size(cache,"*.print");
    CHECK(trim(cache,used,old) <= used && size(cache,"*.theme")+size(cache,"*.print") == used && size(old,"*") == 0);
    CHECK(saved(prints[3],false,10) && trim(cache,0,old) == 0 && size(old,"*") == 0);
    return 0;
}

int main(int argc, char **argv) {
    QCoreApplication app(argc,argv);
    QTemporaryDir temporary;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,temporary.path());
    app.setOrganizationName("SegmentTest");
    const QDir dir(temporary.path());
    return breaks(dir) || copies(dir) || waiting(dir) || replays(dir) || edges(dir) || pieces(dir) || otherSound(dir) || reach(dir) || undecided(dir) || shortened(dir) || removal(dir) || longFiles(dir) || older(dir);
}
