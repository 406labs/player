#include "FingerprintLibrary.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDataStream>
#include <QDateTime>
#include <QFile>
#include <QProcess>
#include <QRandomGenerator>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <cmath>
#include <tuple>
using namespace EpisodeAudio;

#define CHECK(x) do { if (!(x)) { qCritical("Failed at %d: %s",__LINE__,#x); return 1; } } while(false)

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

static bool episode(const QString &path, int index) {
    auto bytes = music(220,index+1);
    const auto intro = music(32,1234), outro = music(48,4567);
    // 13 seconds is exactly 105 hops, exercising the near-identical pair rule.
    bytes.replace((6+index*13)*22050,intro.size(),intro);
    bytes.replace((124+index*13)*22050,outro.size(),outro);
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

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    QTemporaryDir dir;
    CHECK(dir.isValid());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,dir.path());
    app.setOrganizationName("EpisodeTest");
    QRandomGenerator random(19);
    Words a,b;
    for (int i=0; i<1100; ++i) { a << random.generate(); b << random.generate(); }
    for (int i=80; i<330; ++i) b[i+96] = a[i];
    b[79+96] = ~a[79];
    b[330+96] = ~a[330];
    auto m = matches(a,b);
    CHECK(m.size()==1 && m[0].strong && qAbs(m[0].span.first-(80*step+midpoint))<1e-8 &&
          qAbs(m[0].span.second-(330*step+midpoint))<1e-8);
    CHECK(sameRecording(a,a) && !sameRecording(a,b));
    CHECK(matches(Words(700,0),Words(700,0)).isEmpty());
    auto noisy = a;
    for (int i=80; i<330; ++i) noisy[i] ^= (i%13==0 ? 1023u : 31u);
    CHECK(agrees(confirmed(noisy,b,shifted(m[0].span,96*step)),m[0].span));
    for (int i=80; i<120; ++i) noisy[i] = random.generate();
    CHECK(!confirmed(noisy,b,shifted(m[0].span,96*step)).second);
    for (int i=80; i<330; ++i) a[i+460]=a[i];
    CHECK(matches(a,b).size()==2 && !confirmed(a,b,shifted(m[0].span,96*step)).second);
    // Remove the repeated phrase before constructing a unique credit sequence.
    for (int i=80; i<330; ++i) a[i+460]=random.generate();
    for (int i=0; i<1100; ++i) b[i] = i<780 ? random.generate() : a[i];
    const double end = a.size()*step+2*midpoint;
    CHECK(matches(a,b).isEmpty() && matches(a,b,true,end,end+10).isEmpty());
    auto tail = matches(a,b,true,end,end);
    CHECK(tail.size()==1 && tail[0].span.second==end);
    // A short match cannot justify extending a fade to the end of the file.
    CHECK(matches(a.mid(0,1080),b,true,end-20*step,end).isEmpty());
    CHECK(matches(a.mid(0,1040),b,true,end-60*step,end).isEmpty());
    for (int i=400; i<780; ++i) b[i] = a[i];
    const auto early = a.mid(0,1080);
    const double earlyEnd = end-20*step;
    auto credits = matches(early,b,true,earlyEnd,end);
    CHECK(credits.size()==1 && credits.first().strong && credits.first().span.second==earlyEnd);
    auto reverse = matches(b,early,true,end,earlyEnd);
    CHECK(reverse.size()==1 && reverse.first().strong && reverse.first().span.second==end);
    // Credits end at the shorter cut. A logo or extra scene belongs outside
    // the skip range in the longer cut, even with a cached shorter theme.
    for (int suffix : {25, 39, 60}) {
        const auto shorter = a.mid(0,a.size()-suffix);
        const double cut = end-suffix*step;
        auto shortMatch = matches(shorter,b,true,cut,end);
        auto longMatch = matches(b,shorter,true,end,cut);
        CHECK(shortMatch.size()==1 && !shortMatch.first().hasTrailingFootage && shortMatch.first().span.second==cut);
        CHECK(longMatch.size()==1 && longMatch.first().hasTrailingFootage && longMatch.first().span.second==cut);
        Recording ref, target;
        ref.duration = 200+cut;
        ref.interval = shifted(shortMatch.first().span,200);
        ref.hash = "short";
        target.duration = 200+end;
        target.hash = "long";
        Theme known{{},shorter,200,2,{ref}};
        const auto projected = known.match({target,b,200},true);
        CHECK(projected.first==ref.interval.first && projected.second==ref.interval.second);
        auto weak = shorter;
        for (int i=400;i<weak.size();++i) weak[i] ^= 31u;
        CHECK(matches(b,weak,true,end,cut).isEmpty());
        auto broken = shorter;
        broken.last() = ~broken.last();
        CHECK(matches(b,broken,true,end,cut).isEmpty());
    }
    CHECK(matches(a.mid(0,1010),b,true,end-90*step,end).isEmpty());
    CHECK(matches(early,b,true,earlyEnd+10,end+10).isEmpty());
    CHECK(matches(early,b,false,earlyEnd,end).isEmpty());
    QByteArray frames, other;
    for (int i=0; i<48; ++i) {
        QByteArray frame(384,char(40+i*17%200));
        frames += frame;
        other += i<19 ? QByteArray(384,0) : frame;
    }
    CHECK(visualCorrection(frames,other,true)==-.625);
    CHECK(visualCorrection(frames,frames,true)==0);
    CHECK(normalized("eng")==normalized("en") && normalized("und").isEmpty());

    // Only two of the three episodes share the scene after the opening.
    // Each pair is deliberately too noisy to establish a theme by itself.
    std::atomic_uint generation{1};
    for (int extra : {34, 80}) {
        const auto folder = dir.filePath(QString::number(extra));
        Library library(folder,false);
        Words theme;
        for (int i=0; i<800; ++i) theme << random.generate();
        for (int i=0; i<3; ++i) {
            const auto path = dir.filePath(QString::number(i)+".mp4");
            QFile file(path);
            CHECK(file.open(QIODevice::WriteOnly) && file.write("test")==4);
            file.close();
            auto rec = Recording::fromFile(path,{1,0,1,"jpn"},300);
            Words words;
            for (int j=0; j<1600; ++j) words << random.generate();
            for (int j=0; j<720+(i==1 ? 0 : extra); ++j)
                words[350+40*i+j] = theme[j] ^ (i==0 ? 0 : i==1 ? 7 : 11);
            auto raw = QByteArray::fromRawData(reinterpret_cast<const char *>(words.constData()),words.size()*4);
            rec.hash = QCryptographicHash::hash(raw,QCryptographicHash::Sha256).toHex();
            library.remember({rec,words,0});
        }
        CHECK(library.observations().size()==3);
        const auto result = analyze(dir.filePath("0.mp4"),{1,0,1,"jpn"},300,{},folder,generation,1,1);
        if (extra==80) {
            CHECK(!result.opening.second);
        } else {
            CHECK(qAbs(result.offerStart-350*step)<.01 && qAbs(result.opening.second-(1070*step+midpoint))<.01);
            const auto themes = Library(folder,false).themes;
            CHECK(themes.size()==1 && themes.first().required==3);
            for (const auto &member : themes.first().members)
                CHECK(qAbs(length(member.interval)-720*step)<.01);
        }
    }

    // Endings of 700 words from word 300 on, in files where the outro scan starts at 2:30.
    struct File { QString name; int from, to; quint32 noise; };
    Words credits700;
    for (int i=0; i<1000; ++i) credits700 << random.generate();
    const auto fill=[&](const Library &library, const File &f, int place, int age) {
        // from and to say which of the words around the ending this file has. 100 to 800 is the ending itself.
        const auto path=dir.filePath(f.name);
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write("test")!=4) return QString();
        file.close();
        auto rec=Recording::fromFile(path,{1,0,1,""},300);
        Words words;
        for (int i=0; i<1200; ++i) words << random.generate();
        for (int i=f.from; i<f.to; ++i) words[place+i] = credits700[i] ^ f.noise;
        auto raw=QByteArray::fromRawData(reinterpret_cast<const char *>(words.constData()),words.size()*4);
        rec.hash=QCryptographicHash::hash(raw,QCryptographicHash::Sha256).toHex();
        library.remember({rec,words,150});
        // Newer observations are compared first.
        const auto seen=library.observations();
        for (const auto &saved : seen)
            if (library.read(saved).source.path==rec.path) {
                QFile window(saved);
                if (!window.open(QIODevice::ReadWrite) ||
                    !window.setFileTime(QDateTime::currentDateTimeUtc().addSecs(-age),QFileDevice::FileModificationTime)) return QString();
            }
        return path;
    };
    const auto outro=[&](const QString &path, const QString &folder) { return analyze(path,{1,0,1,""},300,{},folder,generation,1,2).ending; };
    const auto ending=[](Span found, int place, int from, int to) {
        const Span expected{150+(place+from)*step+midpoint,150+(place+to)*step+midpoint};
        if (!agrees(found,expected) || qAbs(found.first-expected.first)>1) qCritical() << "Found" << found << "instead of" << expected;
        return qAbs(found.first-expected.first)<=1 && qAbs(found.second-expected.second)<=1;
    };
    // The last scenes of the first two episodes share 9 seconds of music right before the ending. The third shares
    // only the ending with them. That is where the button belongs, whether Player compares all three or
    // has learned the ending from two of them.
    {
        const auto folder=dir.filePath("music");
        Library library(folder,true);
        const auto first=fill(library,{"music1.mp4",27,800,0},200,0);
        CHECK(!fill(library,{"music2.mp4",27,800,31},150,1).isEmpty() && !fill(library,{"music3.mp4",100,800,0},100,2).isEmpty());
        CHECK(ending(outro(first,folder),200,100,800));
    }
    {
        const auto folder=dir.filePath("learned");
        Library library(folder,true);
        const auto learner=fill(library,{"learned1.mp4",27,800,0},200,0);
        CHECK(!fill(library,{"learned2.mp4",100,800,0},100,1).isEmpty());
        CHECK(ending(outro(learner,folder),200,100,800) && Library(folder,true).themes.size()==1);
        const auto next=fill(library,{"learned3.mp4",27,800,31},150,0);
        CHECK(ending(outro(next,folder),150,100,800));
        CHECK(Library(folder,true).themes.size()==1 && Library(folder,true).themes.first().members.size()==3);
    }
    // An older theme that is 7 seconds shorter than the ending, because one of its episodes cuts it, doesn't cut
    // it for the next two. Nor does it when the shared music gets in the way as well.
    for (const bool music : {false,true}) {
        const QString name=music ? "short-music%1" : "short%1", folder=dir.filePath(name.arg(""));
        Library library(folder,true);
        const auto learner=fill(library,{name.arg("1.mp4"),100,800,0},200,0);
        CHECK(!fill(library,{name.arg("2.mp4"),100,740,0},100,1).isEmpty());
        CHECK(ending(outro(learner,folder),200,100,740));
        const auto next=fill(library,{name.arg("3.mp4"),music ? 27 : 100,800,0},150,0);
        if (music) CHECK(!fill(library,{name.arg("4.mp4"),27,800,31},120,1).isEmpty());
        CHECK(!fill(library,{name.arg("5.mp4"),100,800,0},250,2).isEmpty());
        CHECK(ending(outro(next,folder),150,100,800));
    }
    // Other disagreements still give nothing: a near-perfect match with only a piece of the ending, and one
    // that overlaps the match with another episode.
    for (const File &other : {File{"piece",100,450,0},File{"overlap",40,740,0}}) {
        const auto folder=dir.filePath(other.name);
        Library library(folder,true);
        const auto first=fill(library,{other.name+"1.mp4",40,800,0},200,0);
        CHECK(!fill(library,{other.name+"2.mp4",100,800,31},150,1).isEmpty());
        CHECK(!fill(library,{other.name+"3.mp4",other.from,other.to,0},100,2).isEmpty());
        CHECK(!outro(first,folder).second);
    }

    if (QStandardPaths::findExecutable("ffmpeg").isEmpty() || QStandardPaths::findExecutable("ffprobe").isEmpty()) {
        qInfo("Skipping decoded audio fixture. FFmpeg tools unavailable.");
        return 0;
    }
    const QString cache=dir.filePath("cache");
    auto test = [&](int i, const QStringList &files, const QString &dest) {
        return analyze(dir.filePath(QString("Series S01E0%1.wav").arg(i+1)),{0,0,1,""},220,files,dest,generation,1);
    };
    const QStringList names{"Series S01E01.wav","Series S01E02.wav","Series S01E03.wav","Series S01E04.wav"};
    for (int i=0; i<names.size(); ++i) CHECK(episode(dir.filePath(names[i]),i));
    auto check = [](const Result &r, int i) {
        qInfo() << "Episode" << i << r.opening << r.ending;
        return qAbs(r.opening.first-6-i*13)<2 && qAbs(r.opening.second-38-i*13)<2 &&
               qAbs(r.ending.first-124-i*13)<2 && qAbs(r.ending.second-172-i*13)<2;
    };
    CHECK(!test(0,{},cache).opening.second);
    CHECK(Library(cache,false).observations().size()==1);
    CHECK(!test(0,{},cache).opening.second);
    CHECK(check(test(0,names,{}),0));
    // A silent English track must never inherit the Japanese opening,
    // even after the other track has populated the cache.
    const QStringList dual{"Dub S01E01.mkv","Dub S01E02.mkv","Dub S01E03.mkv"};
    for (int i=0; i<dual.size(); ++i) {
        CHECK(QProcess::execute("ffmpeg",{"-nostdin","-loglevel","error",
            "-f","lavfi","-i","anullsrc=r=11025:cl=mono","-i",dir.filePath(names[i]),
            "-map","0:a","-map","1:a","-t","220","-c:a","pcm_s16le",
            "-metadata:s:a:0","language=eng","-metadata:s:a:1","language=jpn",dir.filePath(dual[i])})==0);
    }
    const auto dubCache=dir.filePath("dub-cache");
    const auto dubbed=[&](Track track) {
        return analyze(dir.filePath(dual.first()),track,220,dual,dubCache,generation,1);
    };
    CHECK(check(dubbed({1,1,2,"jpn"}),0));
    const auto silent=dubbed({0,0,2,"eng"});
    CHECK(!silent.opening.second && !silent.ending.second);
    CHECK(check(dubbed({1,1,2,"ja"}),0));
    // One episode of a Japanese season is tagged as English. It must learn from
    // its neighbors, and meet the theme they learned without it.
    const QStringList tagged{"Tag S01E01.mka","Tag S01E02.mka","Tag S01E03.mka","Tag S01E04.mka"};
    for (int i=0; i<tagged.size(); ++i)
        CHECK(QProcess::execute("ffmpeg",{"-nostdin","-loglevel","error","-i",dir.filePath(names[i]),"-c:a","copy",
            "-metadata:s:a:0",i==0 ? "language=eng" : "language=jpn",dir.filePath(tagged[i])})==0);
    const auto sole=[&](int i, const QStringList &files, const QString &dest) {
        return analyze(dir.filePath(tagged[i]),{0,0,1,i==0 ? "eng" : "jpn"},220,files,dest,generation,1);
    };
    CHECK(check(sole(0,tagged,{}),0));
    const auto tagCache=dir.filePath("tag-cache");
    CHECK(check(sole(1,tagged.mid(1),tagCache),1));
    CHECK(check(sole(0,{},tagCache),0));
    // Opened first, the mislabeled episode leads the theme. A dual-audio file
    // still meets it in Japanese, and its silent English track does not.
    const auto ledCache=dir.filePath("led-cache");
    CHECK(check(sole(0,tagged,ledCache),0));
    const auto led=dir.filePath(dual[2]);
    CHECK(check(analyze(led,{1,1,2,"jpn"},220,{},ledCache,generation,1),2));
    const auto quiet=analyze(led,{0,0,2,"eng"},220,{},ledCache,generation,1);
    CHECK(!quiet.opening.second && !quiet.ending.second);
    // The silent track of a neighbor, played last, must not hide its Japanese
    // track. That one may be in the cache too, or only in the folder.
    for (bool cached : {true,false}) {
        const auto playedCache=dir.filePath(cached ? "played-cache" : "silent-cache");
        const auto neighbor=dir.filePath(dual[1]);
        if (cached) analyze(neighbor,{1,1,2,"jpn"},220,{},playedCache,generation,1);
        analyze(neighbor,{0,0,2,"eng"},220,{},playedCache,generation,1);
        CHECK(Library(playedCache,false).observations().size()==(cached ? 2 : 1));
        const QStringList folder = cached ? QStringList{} : dual.mid(1);
        CHECK(check(analyze(dir.filePath(dual[2]),{1,1,2,"jpn"},220,folder,playedCache,generation,1),2));
    }
    // A single track also meets the second track of dual-audio neighbors.
    const auto lone=dir.filePath("Dub S01E04.wav");
    CHECK(QFile::copy(dir.filePath(names[3]),lone));
    CHECK(check(analyze(lone,{0,0,1,"jpn"},220,dual+QStringList{"Dub S01E04.wav"},{},generation,1),3));
    // Two releases of one episode share its scenes, so a match between them is
    // no theme, however they spell the title. The next episode does count.
    for (const QString &other : {"Twin - S1E01 - dub.wav","Twin 1x02.wav"}) {
        const auto first=dir.filePath("The Twin S01E01.wav"), second=dir.filePath(other), twinCache=second+"-cache";
        CHECK((QFile::exists(first) || QFile::copy(dir.filePath(names[1]),first)) && QFile::copy(dir.filePath(names[2]),second));
        analyze(first,{0,0,1,"jpn"},220,{},twinCache,generation,1);
        const auto twin=analyze(second,{0,0,1,"spa"},220,{},twinCache,generation,1);
        CHECK(other.contains("1x02") ? check(twin,2) : !twin.opening.second && !twin.ending.second);
    }
    // Times follow the picture when the audio starts late or has a gap. The
    // second episode has its opening at 19 s and its ending at 137 s.
    const QStringList picture{"-f","lavfi","-i","color=black:s=32x32:r=5:d=220"};
    const auto make=[&](const QString &name, const QStringList &before, const QStringList &after) {
        return QProcess::execute("ffmpeg",QStringList{"-nostdin","-loglevel","error"}+picture+before+
            QStringList{"-i",dir.filePath(names[1]),"-map","0:v","-map","1:a","-c:v","mpeg2video","-r","25"}+
            after+QStringList{dir.filePath(name)})==0;
    };
    const auto began=[&](const QString &name) {
        QProcess probe;
        probe.start("ffprobe",{"-v","error","-show_entries","format=start_time","-of","csv=p=0",dir.filePath(name)});
        return probe.waitForFinished(30000) ? probe.readAllStandardOutput().trimmed().toDouble() : -1;
    };
    const auto placed=[](const Result &r, double opening, double ending) {
        const bool ok = qAbs(r.opening.first-opening)<2 && qAbs(r.opening.second-opening-32)<2 &&
                        qAbs(r.ending.first-ending)<2 && qAbs(r.ending.second-ending-48)<2;
        if (!ok) qCritical() << r.opening << r.ending << "instead of" << opening << ending;
        return ok;
    };
    const auto lateCache=dir.filePath("late-cache");
    const auto timed=[&](const QString &name, double duration) {
        return analyze(dir.filePath(name),{1,0,1,""},duration,{},lateCache,generation,1,3,began(name));
    };
    // A neighbor in the folder has its own start time. TS files begin after 0.
    CHECK(make("Series S01E07.ts",{"-itsoffset","8"},{"-c:a","mp2","-ar","22050"}) && began("Series S01E07.ts")>1);
    CHECK(check(test(0,{names[0],"Series S01E07.ts",names[2]},lateCache),0));
    CHECK(placed(timed("Series S01E07.ts",228),27,145));
    CHECK(trim(lateCache,0)==0 && check(test(0,names,lateCache),0));
    CHECK(placed(timed("Series S01E07.ts",228),27,145));
    const QStringList pcm{"-c:a","pcm_s16le"};
    CHECK(make("Series S01E08.mkv",{"-itsoffset","8"},pcm) && placed(timed("Series S01E08.mkv",228),27,145));
    CHECK(make("Series S01E09.mkv",{},pcm+QStringList{"-output_ts_offset","5"}) && began("Series S01E09.mkv")>4);
    CHECK(placed(timed("Series S01E09.mkv",220),19,137));
    // Nothing recorded for a while before the opening, then before the ending.
    for (const auto &[name,from,to] : {std::tuple("Series S01E10.mkv",5,12),std::tuple("Series S01E11.mkv",115,125)}) {
        const auto drop=QString("noise=drop=gte(pts*tb\\,%1)*lt(pts*tb\\,%2)").arg(from).arg(to);
        CHECK(make(name,{},pcm+QStringList{"-bsf:a",drop}) && placed(timed(name,220),19,137));
    }
    // One channel is the inverse of the other, which mono silences. Its fingerprint still matches
    // the theme that the other episodes taught.
    CHECK(QProcess::execute("ffmpeg",{"-nostdin","-loglevel","error","-i",dir.filePath(names[1]),
        "-af","pan=stereo|c0=c0|c1=-1*c0","-c:a","flac",dir.filePath("Series S01E12.mka")})==0);
    CHECK(check(analyze(dir.filePath("Series S01E12.mka"),{0,0,1,""},220,{},lateCache,generation,1),1));
    // Filter support straddles the cuts. If either pair is too noisy,
    // a third independent recording must establish the theme.
    test(1,{},cache);
    CHECK(check(test(2,{},cache),2));
    CHECK(Library(cache,false).themes.size()==1 && Library(cache,false).observations().isEmpty());
    for (int i=0; i<3; ++i) CHECK(QFile::remove(dir.filePath(names[i])));
    CHECK(check(test(3,{},cache),3));
    CHECK(check(test(3,{},cache),3));
    CHECK(Library(cache,false).themes.first().members.size()>=3);
    // A release sped up by 2% with its pitch kept still meets the learned theme.
    const auto faster=dir.filePath("Series S01E05.wav");
    CHECK(QProcess::execute("ffmpeg",{"-nostdin","-loglevel","error","-i",dir.filePath(names[3]),
        "-af","atempo=1.02","-c:a","pcm_s16le",faster})==0);
    const auto sped=analyze(faster,{0,0,1,""},220/1.02,{},cache,generation,1);
    qInfo() << "Faster" << sped.opening << sped.ending;
    CHECK(qAbs(sped.opening.first-45.5/1.02)<2 && qAbs(sped.opening.second-77.3/1.02)<2);
    CHECK(qAbs(sped.ending.first-163.5/1.02)<2 && qAbs(sped.ending.second-211.1/1.02)<2);
    CHECK(trim(cache,1000000)>0);
    CHECK(!trim(cache,0) && Library(cache,false).themes.isEmpty());
    generation = 2;
    CHECK(!test(3,{},cache).opening.second && !trim(cache,1000000));
    return 0;
}
