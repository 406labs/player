#include "FingerprintLibrary.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDataStream>
#include <QFile>
#include <QProcess>
#include <QRandomGenerator>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <cmath>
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
    Recording language;
    language.track={1,0,2,"spa"};
    CHECK(!language.accepts({1,1,2,"es"}) && !language.accepts({1,0,1,"eng"}));
    CHECK(language.accepts({1,0,2,"es"}));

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
