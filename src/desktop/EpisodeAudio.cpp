#include "SegmentSearch.h"
#include "MediaExtraction.h"
#include "MediaProcess.h"
#include <QBuffer>
#include <QDeadlineTimer>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>
#include <cmath>
#ifdef Q_OS_WIN
#include <windows.h>
#else
#include <sys/resource.h>
#endif

namespace EpisodeAudio {
// Reading a whole movie takes long on a network or USB drive, and few have more than an opening and
// credits. So only the first 15 minutes and the last 10 of a longer file are read.
constexpr double wholeUpTo = 5400, fromStart = 900, fromEnd = 600;

class Analysis {
public:
    Analysis(const std::atomic_uint &generation, unsigned request, const QStringList &files)
        : generation(generation), request(request), files(files) {}
    bool stopped() const { return generation.load()!=request || deadline.hasExpired(); }

    // Hands over the output as it arrives. A slow drive can take its time, but not without sending anything.
    bool run(const QString &program, const QStringList &args, const std::function<void(const QByteArray &)> &data, qint64 idle = 60000) const {
        if (stopped() || idle <= 0) return false;
        MediaProcess process;
        process.setStandardErrorFile(MediaProcess::nullDevice());
        // The picture and sound of what is playing come first.
#ifdef Q_OS_WIN
        process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *a) { a->flags |= BELOW_NORMAL_PRIORITY_CLASS; });
#endif
        process.start(program,args);
        if (!process.waitForStarted(3000)) return false;
#ifndef Q_OS_WIN
        setpriority(PRIO_PROCESS,id_t(process.processId()),10);
#endif
        QDeadlineTimer limit(idle);
        while (!stopped() && !limit.hasExpired()) {
            const bool ended = process.waitForFinished(100) || process.state()==QProcess::NotRunning;
            if (const auto output = process.readAllStandardOutput(); !output.isEmpty()) {
                data(output);
                limit.setRemainingTime(idle);
            }
            if (ended) return !stopped() && process.exitCode()==0 && process.exitStatus()==QProcess::NormalExit;
        }
        process.kill();
        process.waitForFinished();
        return false;
    }
    QByteArray output(const QString &program, const QStringList &args, qint64 idle = 60000) const {
        QByteArray all;
        return run(program,args,[&](const QByteArray &part) { all += part; },idle) ? all : QByteArray();
    }

    Recording probe(const QString &path, const Track &requested) const {
        const auto doc = QJsonDocument::fromJson(output("ffprobe",{"-v","error","-protocol_whitelist","file,pipe",
            "-select_streams","a","-show_entries","stream=index:stream_tags=language:format=duration,start_time","-of","json",path})).object();
        const auto duration = doc["format"].toObject()["duration"].toString().toDouble();
        const auto streams = doc["streams"].toArray();
        if (!std::isfinite(duration) || duration<100 || streams.isEmpty()) return {};
        auto language = [&](int i) { return streams[i].toObject()["tags"].toObject()["language"].toString(); };
        // The tag only picks which track to compare. Tags are often wrong or
        // missing, so a mismatch never rules out a file. The audio decides.
        const auto tag = normalized(requested.language);
        QList<int> matching;
        for (int i=0; !tag.isEmpty() && i<streams.size(); ++i)
            if (normalized(language(i))==tag) matching.append(i);
        int ordinal = requested.ordinal;
        if (!matching.isEmpty() && !matching.contains(ordinal)) ordinal = matching.first();
        if (ordinal<0 || ordinal>=streams.size()) ordinal = 0;
        const int stream = streams[ordinal].toObject()["index"].toInt(-1);
        auto recording = Recording::fromFile(path,{stream,ordinal,int(streams.size()),language(ordinal)},duration);
        recording.start = doc["format"].toObject()["start_time"].toString().toDouble();
        return recording;
    }

    // The fingerprints of one stretch, and how loud its loudest few seconds are.
    struct Sound { Words words; double level = 0; };
    Sound listen(const Recording &r, double from, double seconds, const QString &filters = "aresample=11025") const {
        constexpr qsizetype block = 65536;
        Fingerprinter fingerprinter;
        QByteArray waiting;
        Sound sound;
        const auto take = [&](qsizetype size) {
            auto pcm = waiting.first(size);
            waiting.remove(0,size);
            fingerprinter.feed(pcm);
            QBuffer buffer(&pcm);
            if (buffer.open(QIODevice::ReadOnly)) sound.level = qMax(sound.level,MediaExtraction::level(buffer));
        };
        const bool read = run("ffmpeg",QStringList{"-v","error","-nostdin","-threads","1","-protocol_whitelist","file,pipe"} +
            MediaExtraction::timedAudio({"-i",r.path,"-map","0:"+QString::number(r.track.stream)},r.start,11025,from,seconds,
                // FFmpeg takes more than twice as long to pass the sound on in small pieces.
                filters+",asetnsamples=n=2048:p=0") +
            QStringList{"pipe:1"},[&](const QByteArray &part) {
                waiting += part;
                while (waiting.size() >= block) take(block);
            });
        if (!read) return {};
        take(waiting.size());
        sound.words = fingerprinter.finish();
        return sound;
    }

    Print decode(Recording r) const {
        if (r.path.isEmpty() || r.track.stream<0 || stopped()) return {};
        Print print;
        const auto read = [&](double from, double seconds, bool last) {
            auto sound = listen(r,from,seconds);
            // Sound that is inverted in one channel is only in the difference.
            if (MediaExtraction::faint(sound.level) && !stopped())
                if (const auto other = listen(r,from,seconds,MediaExtraction::difference(11025));
                    other.level >= MediaExtraction::cancelling(sound.level)) sound = other;
            if (sound.words.size() > 180) print.parts.append({sound.words,from,last});
        };
        if (r.duration <= wholeUpTo) read(0,0,true);
        else {
            read(0,fromStart,false);
            read(r.duration-fromEnd,fromEnd,true);
        }
        if (print.parts.isEmpty() || stopped() || !r.sameFile(Recording::fromFile(r.path,r.track,r.duration))) return {};
        r.hash = soundOf(print.parts);
        print.source = r;
        return print;
    }

    // A nearby file, from what is saved if possible. read tells whether it had to be read.
    Print neighbor(const QString &path, const Episode &episode, const Track &wanted, const Library &library, bool &read) const {
        const auto file = Recording::fromFile(path,wanted,0);
        const auto saved = library.saved(file);
        const auto current = [&](Print p) { p.source.episode = episode; return p; };
        const auto language = normalized(wanted.language);
        for (const auto &p : saved) {
            const auto &t = p.source.track;
            if (p.complete && (t.count==1 || (language.isEmpty() ? t.ordinal==wanted.ordinal : normalized(t.language)==language))) return current(p);
        }
        auto recording = probe(path,wanted);
        recording.episode = episode;
        for (const auto &p : saved)
            if (p.complete && p.source.track.stream==recording.track.stream) return current(p);
        read = true;
        return decode(recording);
    }

    // A break starts and ends with a cut, which its own picture shows. Fingerprints of sound that is the same from
    // one moment on find that moment up to 1.3 seconds late. They find the end up to 0.8 seconds early, or up to
    // 1.4 seconds late when the next scene starts quietly. Without a clear cut, the sound decides. Nothing at all
    // when the picture can't be read.
    Span cuts(const Recording &r, Span sound) const {
        const auto edge = [&](double time, bool start) -> std::optional<double> {
            const Span within{qMax(0.,time-1.5),start ? time : time+.8};
            constexpr double margin = .25;
            const auto from = qMax(0.,within.first-margin);
            const auto text = output("ffmpeg",{"-v","error","-nostdin","-threads","1","-copyts",
                "-ss",QString::number(from,'f',6),"-t",QString::number(within.second+margin-from,'f',6),
                "-protocol_whitelist","file,pipe","-i",r.path,"-map","0:V:0",
                "-vf","scale=48:27:flags=area,format=yuv444p,settb=1/1000000,signalstats,metadata=print:key=lavfi.signalstats.YDIF:file=-",
                "-threads","1","-f","null","-"});
            // Two lines for each frame, such as "frame:0 pts:720219500 pts_time:720.22" and "lavfi.signalstats.YDIF=0.7".
            QList<Change> changes;
            for (const auto &line : text.split('\n')) {
                if (const auto pts = line.indexOf("pts:"); line.startsWith("frame:") && pts > 0)
                    changes.append({line.mid(pts+4).trimmed().split(' ').first().toLongLong()/1e6-r.start,0});
                else if (const auto value = line.indexOf('='); value > 0 && !changes.isEmpty())
                    changes.last().amount = line.mid(value+1).trimmed().toDouble();
            }
            if (changes.isEmpty()) return std::nullopt;
            return pictureCut(changes,within,start).value_or(time);
        };
        const auto first = edge(sound.first,true), second = edge(sound.second,false);
        return first && second && *first < *second ? Span{*first,*second} : Span{};
    }

    // The picture shows the exact cuts, when another episode with the same opening is there to compare.
    Span refine(const Recording &target, Span interval, const Theme &theme) const {
        // Only decode a live neighbor, never a path that is only in the saved data.
        for (const auto &member : theme.members) {
            const auto &ref = member.source;
            const auto name = QFileInfo(ref.path).fileName();
            if (ref.path==target.path || !files.contains(name) ||
                QFileInfo(QFileInfo(target.path).dir(),name).canonicalFilePath()!=ref.path ||
                !ref.sameFile(Recording::fromFile(ref.path,ref.track,ref.duration))) continue;
            const auto known = member.places.first().span;
            QDeadlineTimer budget(5000);
            auto frames = [&](const QString &file,double time) {
                if (time<3) return QByteArray{};
                return output("ffmpeg",{"-v","error","-nostdin","-threads","1","-ss",QString::number(time-3,'f',6),
                    "-protocol_whitelist","file,pipe","-i",file,"-map","0:V:0","-t","6","-vf",
                    "fps=8,scale=24:16:flags=area,format=gray","-threads","1","-f","rawvideo","pipe:1"},budget.remainingTime());
            };
            auto adjust = [&](double time,double other,bool start) {
                auto a = frames(target.path,time);
                if (a.isEmpty()) return time;
                return time + visualCorrection(a,frames(ref.path,other),start);
            };
            const Span visual{adjust(interval.first,known.first,true),adjust(interval.second,known.second,false)};
            return visual.first >= 0 && length(visual) > 0 && visual.second <= target.duration ? visual : interval;
        }
        return interval;
    }
private:
    const std::atomic_uint &generation;
    unsigned request;
    const QStringList &files;
    QDeadlineTimer deadline{300000};
};

static QList<Segment> describe(const Search &search, const Recording &source) {
    QList<Segment> segments;
    for (const auto &found : search.segments(true)) {
        const auto &visual = found.theme->member(source)->places[found.place].visual;
        const auto span = visual.second ? visual : found.span;
        const auto kind = kindOf(found.span,source.duration);
        // A word's time is the middle of what it covers, so an opening can start a little earlier, often at 0.
        // Anywhere else, that would be the end of the scene before it.
        double offer = span.first;
        if (kind == Kind::Intro && span.first==found.span.first) {
            offer -= midpoint;
            // The first moment two files share is found up to 1.2 seconds late.
            if (offer < 1.2) offer = 0;
        }
        segments.append({span,kind,offer,automatic(kind,length(found.theme->interval),found.others),
                         span.first!=found.span.first,span.second!=found.span.second});
    }
    return segments;
}

QList<Segment> analyze(const QString &path, Track track, double duration, const QStringList &files,
                       const QString &cache, const std::atomic_uint &generation, unsigned request, double start,
                       const std::function<void(const QList<Segment> &)> &progress) {
    if (generation.load()!=request || !std::isfinite(duration) || duration<100) return {};
    auto source = Recording::fromFile(path,track,duration);
    if (source.path.isEmpty()) return {};
    source.start = start;
    // Files without a number belong to their folder, however it was opened.
    const QDir folder(QFileInfo(path).dir().canonicalPath());
    source.episode = episodeOf(folder.filePath(QFileInfo(path).fileName()),files);
    Analysis analysis(generation,request,files);
    const auto stopped = [&] { return analysis.stopped(); };
    Library library(cache,source.episode);

    Print subject{source,{},false,{}};
    for (const auto &p : library.saved(source))
        if (p.source.sameFile(source)) {
            subject = p;
            subject.source.start = start;
            subject.source.episode = source.episode;
        }

    // The nearest episodes in the folder. Files without an episode number go by their place in the list.
    struct Nearby { int away, apart; QString name; Episode episode; };
    QList<Nearby> nearby;
    const int index = files.indexOf(QFileInfo(path).fileName());
    for (int i = 0; index>=0 && i<files.size(); ++i) {
        const auto episode = episodeOf(folder.filePath(files[i]),files);
        if (i==index || episode.show!=source.episode.show || episode.known()!=source.episode.known() ||
            (episode.known() && episode==source.episode)) continue;
        nearby.append({distance(episode,source.episode),qAbs(i-index),files[i],episode});
    }
    std::stable_sort(nearby.begin(),nearby.end(),[](const Nearby &a, const Nearby &b) {
        return a.away==b.away ? a.apart<b.apart : a.away<b.away;
    });
    constexpr int always = 3, more = 3, furthest = 13;
    struct Other { QString file; Episode episode; bool saved; };
    QList<Other> others;
    for (const auto &other : std::as_const(nearby)) {
        if (others.size()==furthest) break;
        const auto file = QFileInfo(folder,other.name).canonicalFilePath();
        if (file.isEmpty() || file==source.path) continue;
        others.append({file,other.episode,std::any_of(library.prints.cbegin(),library.prints.cend(),[&](const Print &p) {
            return p.complete && p.source.path==file;
        })});
    }
    // How many of them to compare, by what is known now: the three nearest. While the opening or the ending is
    // missing, or could be longer, up to three more that were never read.
    const auto wanted = [&](const Search &search) {
        const bool enough = search.complete() && !search.undecided();
        int count = 0, read = 0;
        while (count < others.size() && (count < always || (!enough && read < more))) {
            if (count >= always && !others[count].saved) ++read;
            ++count;
        }
        return count;
    };
    int seen = 0;
    const auto describeNow = [&](Search &search) {
        QList<Episode> unread;
        for (int i = seen; i < wanted(search); ++i) if (!others[i].saved) unread.append(others[i].episode);
        search.expect(unread);
        return describe(search,source);
    };

    if (!subject.complete) {
        // What is known about this file already needs no reading.
        Search known(library,subject,stopped);
        if (progress && std::any_of(library.themes.cbegin(),library.themes.cend(),[&](const Theme &t) { return t.member(source); }))
            progress(describeNow(known));
        auto print = analysis.decode(source);
        // Without sound to compare, what is known stands.
        if (print.parts.isEmpty()) return describeNow(known);
        subject = print;
        library.save(subject);
    }
    Search search(library,subject,stopped);
    const auto report = [&] { if (progress && !stopped()) progress(describeNow(search)); };
    report();
    library.add(subject);
    search.recognize();
    report();

    search.compareSaved();
    report();

    while (!stopped() && seen < wanted(search)) {
        auto &other = others[seen];
        bool read = false;
        const auto print = analysis.neighbor(other.file,other.episode,source.track,library,read);
        other.saved = !read;
        ++seen;
        if (print.parts.isEmpty()) continue;
        library.save(print);
        library.add(print);
        search.recognize();
        search.compare(print);
        report();
    }
    library.save(subject);
    report();

    // The picture is read once, for breaks and short openings. Breaks need only this file, so they come first.
    for (const bool breaks : {true,false})
        for (const auto &found : search.segments(true)) {
            auto &place = found.theme->members[found.theme->member(source)-found.theme->members.constData()].places[found.place];
            const bool isBreak = kindOf(found.span,duration) == Kind::Break;
            if (stopped() || place.visual.second || isBreak != breaks) continue;
            if (!isBreak && (found.span.first>=duration/2 || length(found.span)<28 || length(found.span)>=40)) continue;
            const auto visual = isBreak ? analysis.cuts(source,found.span) : analysis.refine(source,found.span,*found.theme);
            if (stopped() || !visual.second) continue;
            place.visual = visual;
            library.save(*found.theme);
            report();
        }
    // A slow drive can use up the time. What the unread episodes could still change waits for the next try.
    const auto result = describeNow(search);
    return generation.load()==request && source.sameFile(Recording::fromFile(path,track,duration)) ? result : QList<Segment>{};
}
}
