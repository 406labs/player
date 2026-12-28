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

static Result describe(const Search &search, const Recording &source, bool brief) {
    Result result;
    const double duration = source.duration;
    for (const auto &found : search.segments(brief)) {
        const auto &visual = found.theme->member(source)->places[found.place].visual;
        const auto span = visual.second ? visual : found.span;
        const double offer = span.first==found.span.first ? qMax(0.,span.first-midpoint) : span.first;
        result.segments.append({span,kindOf(found.span,duration),offer});
        // Until breaks have their own button, show one opening and one ending, where they were always looked for.
        const double seconds = length(found.span);
        if (seconds < longEnough) continue;
        if (found.span.first < duration/2) {
            if (seconds > 180 || found.span.second > fromStart || seconds <= length(result.opening)) continue;
            result.opening = span;
            result.offerStart = offer;
        } else if (found.span.first >= duration-fromEnd && seconds > length(result.ending)) result.ending = span;
    }
    return result;
}

Result analyze(const QString &path, Track track, double duration, const QStringList &files,
               const QString &cache, const std::atomic_uint &generation, unsigned request, double start,
               const std::function<void(const Result &)> &progress) {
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
    // What is known about this file already needs no reading.
    if (progress && std::any_of(library.themes.cbegin(),library.themes.cend(),[&](const Theme &t) { return t.member(source); }))
        progress(describe(Search(library,subject,stopped),source,false));
    if (!subject.complete) {
        auto print = analysis.decode(source);
        // Without sound to compare, what is known stands.
        if (print.parts.isEmpty()) return describe(Search(library,subject,stopped),source,false);
        subject = print;
        library.save(subject);
    }
    Search search(library,subject,stopped);
    const auto report = [&] { if (progress && !stopped()) progress(describe(search,source,false)); };
    library.add(subject);
    search.recognize();
    report();

    search.compareSaved();
    report();

    // Then the nearest episodes in the folder. Files without an episode number go by their place in the list.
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
    // The three nearest. While the opening or the ending is missing, or could be longer, up to three more that
    // were never read.
    constexpr int always = 3, more = 3, furthest = 13;
    int seen = 0, extra = 0;
    for (const auto &other : std::as_const(nearby)) {
        if (stopped() || seen==furthest) break;
        const auto file = QFileInfo(folder,other.name).canonicalFilePath();
        if (file.isEmpty() || file==source.path) continue;
        if (++seen > always) {
            const auto found = describe(search,source,false);
            if (extra==more || (found.opening.second && found.ending.second && !search.undecided())) break;
        }
        bool read = false;
        const auto print = analysis.neighbor(file,other.episode,source.track,library,read);
        if (seen > always && read) ++extra;
        if (print.parts.isEmpty()) continue;
        library.save(print);
        library.add(print);
        search.recognize();
        search.compare(print);
        report();
    }
    library.save(subject);

    // Short openings are refined once, with the picture.
    for (const auto &found : search.segments(false)) {
        auto &place = found.theme->members[found.theme->member(source)-found.theme->members.constData()].places[found.place];
        if (place.visual.second || found.span.first>=duration/2 || length(found.span)<28 || length(found.span)>=40) continue;
        const auto visual = analysis.refine(source,found.span,*found.theme);
        if (stopped()) break;
        place.visual = visual;
        library.save(*found.theme);
    }
    // A slow drive can use up the time. Short segments need every nearby episode, so they wait for the next try.
    const auto result = describe(search,source,!stopped());
    return generation.load()==request && source.sameFile(Recording::fromFile(path,track,duration)) ? result : Result{};
}
}
