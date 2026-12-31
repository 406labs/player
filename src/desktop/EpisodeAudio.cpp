#include "SegmentSearch.h"
#include "MediaExtraction.h"
#include <QBuffer>
#include <QDeadlineTimer>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QScopeGuard>
#include <QSet>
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
    bool run(const QString &program, const QStringList &args, const std::function<void(const QByteArray &)> &data, QByteArray *errors = nullptr) const {
        constexpr qint64 idle = 60000;
        if (stopped()) return false;
        auto *process = new MediaProcess;
        // One that takes its time to end holds up neither the next file nor quitting.
        const auto leave = qScopeGuard([&process] { MediaExtraction::stop(process); });
        if (!errors) process->setStandardErrorFile(MediaProcess::nullDevice());
        // The picture and sound of what is playing come first.
#ifdef Q_OS_WIN
        process->setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *a) { a->flags |= BELOW_NORMAL_PRIORITY_CLASS; });
#endif
        QDeadlineTimer limit(idle);
        if (!MediaExtraction::startAndBlock(process,program,args,[&] { return stopped() || limit.hasExpired(); }) ||
            !process->waitForStarted(3000)) return false;
#ifndef Q_OS_WIN
        setpriority(PRIO_PROCESS,id_t(process->processId()),10);
#endif
        limit.setRemainingTime(idle);
        while (!stopped() && !limit.hasExpired()) {
            const bool ended = process->waitForFinished(100) || process->state()==QProcess::NotRunning;
            if (const auto output = process->readAllStandardOutput(); !output.isEmpty()) {
                data(output);
                limit.setRemainingTime(idle);
            }
            if (errors) *errors += process->readAllStandardError();
            if (ended) return !stopped() && process->exitCode()==0 && process->exitStatus()==QProcess::NormalExit;
        }
        return false;
    }
    QByteArray output(const QString &program, const QStringList &args) const {
        QByteArray all;
        return run(program,args,[&](const QByteArray &part) { all += part; }) ? all : QByteArray();
    }

    double startOf(const QString &path) const {
        return output("ffprobe",{"-v","error","-protocol_whitelist","file,pipe","-show_entries","format=start_time","-of","csv=p=0",path}).trimmed().toDouble();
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

    // The picture around a time, as small frames. Nothing when it can't be read.
    std::optional<View> look(const Recording &r, double time) const {
        const Span span{qMax(0.,time-viewed),qMin(r.duration,time+viewed)};
        QByteArray frames, lines;
        // In 4K, one thread takes 25 seconds for this.
        const bool read = run("ffmpeg",{"-v","error","-nostdin","-threads","2","-copyts",
            "-ss",QString::number(span.first,'f',6),"-t",QString::number(length(span),'f',6),
            "-protocol_whitelist","file,pipe","-i",r.path,"-map","0:V:0",
            // Raw frames have no times, so those come another way.
            "-vf",QString("scale=%1:%2:flags=area,format=gray,settb=1/1000000,metadata=add:key=t:value=0,"
                          "metadata=print:key=t:file='pipe\\:2'").arg(View::columns*viewScale).arg(View::rows*viewScale),
            "-fps_mode","passthrough","-threads","1","-f","rawvideo","pipe:1"},[&](const QByteArray &part) { frames += part; },&lines);
        // One line for each frame, such as "frame:0 pts:720219500 pts_time:720.22".
        QList<double> times;
        for (const auto &line : lines.split('\n'))
            if (const auto pts = line.indexOf("pts:"); line.startsWith("frame:") && pts > 0)
                times.append(line.mid(pts+4).trimmed().split(' ').first().toLongLong()/1e6-r.start);
        if (!read || times.isEmpty()) return std::nullopt;
        return viewOf(span,times,frames);
    }

    // Where a segment starts and ends by its picture. Its sound gives both only to within a few seconds. room is what the
    // segments next to it leave. When it was compared before, this only looks once more at an edge that still has the time
    // from the sound. That reads no other episode.
    struct Exact { Span span; bool compared = false; };
    std::optional<Exact> exact(const Print &subject, const Search::Found &found, Span room, Library &library) const {
        const auto &source = subject.source;
        const auto &place = found.theme->member(source)->places[found.place];
        const bool again = place.compared;
        constexpr int enough = 3;
        // The other episodes with this segment. The fingerprints of some may not be saved any longer.
        struct Other { const Print *print; double later; };
        QList<Other> others;
        const auto key = [](const Recording &r) {
            return r.episode.known() ? QString("%1.%2").arg(r.episode.season).arg(r.episode.number) : r.sound();
        };
        QSet<QString> missing;
        for (const auto &member : found.theme->members) {
            const auto print = std::find_if(library.prints.cbegin(),library.prints.cend(),[&](const Print &p) { return p.source.sameFile(member.source); });
            const bool gone = print == library.prints.cend();
            if (gone ? key(member.source) == key(source) : sameEpisode(*print,subject)) continue;
            for (const auto &p : member.places) {
                if (qAbs(p.span.first/member.source.duration-place.span.first/source.duration) > samePlace) continue;
                if (gone) { missing.insert(key(member.source)); continue; }
                std::optional<double> later;
                for (const auto &a : subject.parts)
                    for (const auto &b : print->parts) if (!later) later = laterBy(a,b,place.span,p.span.first-place.span.first);
                if (!later) continue;
                others.append({&*print,*later});
            }
        }
        std::stable_sort(others.begin(),others.end(),[&](const Other &a, const Other &b) {
            return distance(a.print->source.episode,source.episode) < distance(b.print->source.episode,source.episode);
        });
        const auto saved = [&](const Other &other, double edge, bool start) -> std::optional<View> {
            const auto wanted = needed(edge+other.later,start);
            for (const auto &view : library.views(other.print->source))
                if (view.span.first <= qMax(0.,wanted.first) && view.span.second >= qMin(other.print->source.duration,wanted.second)) return view;
            return std::nullopt;
        };
        // Only a neighbor that is there, never a path that is only in the saved data.
        const auto readable = [&](const Recording &r) {
            const auto name = QFileInfo(r.path).fileName();
            return files.contains(name) && QFileInfo(QFileInfo(source.path).dir(),name).canonicalFilePath() == r.path &&
                   r.sameFile(Recording::fromFile(r.path,r.track,r.duration));
        };

        Exact result{again ? place.exact : found.span,true};
        const auto open = [&](bool start) {
            const double edge = start ? found.span.first : found.span.second;
            return !fileEdge(edge,source.duration) && edge == (start ? result.span.first : result.span.second);
        };
        if (again) {
            // With fewer episodes than there can have been the last time, an edge could get worse. So that waits.
            // Another copy of the same episode was never compared, so it doesn't count.
            const auto episodes = [&](const auto &counts) {
                QList<const Print *> all;
                for (const auto &other : std::as_const(others))
                    if (all.size() < enough && counts(other) && std::none_of(all.cbegin(),all.cend(),[&](const Print *p) {
                            return sameEpisode(*p,*other.print);
                        })) all.append(other.print);
                return all.size();
            };
            for (const auto &other : std::as_const(others)) missing.remove(key(other.print->source));
            const auto all = qMin<qsizetype>(enough,episodes([](const Other &) { return true; })+missing.size());
            for (const bool start : {true,false})
                if (open(start) && episodes([&](const Other &other) {
                        return saved(other,start ? found.span.first : found.span.second,start).has_value();
                    }) < all) return std::nullopt;
        // Nothing more to learn than the last time.
        } else if (place.exact.second && std::none_of(others.cbegin(),others.cend(),[&](const Other &other) {
            return readable(other.print->source) || ((fileEdge(found.span.first,source.duration) || saved(other,found.span.first,true)) &&
                                                       (fileEdge(found.span.second,source.duration) || saved(other,found.span.second,false)));
        })) return std::nullopt;
        for (const bool start : {true,false}) {
            auto &edge = start ? result.span.first : result.span.second;
            if (again && !open(start)) continue;
            if (const auto file = fileEdge(edge,source.duration)) { edge = *file; continue; }
            const auto mine = look(source,edge);
            if (!mine) return std::nullopt;
            library.save(source,mine->brief());
            QList<Reference> references;
            QList<const Print *> compared;
            int read = 0;
            bool any = false;
            for (const auto &other : std::as_const(others)) {
                if (references.size() == enough || stopped()) break;
                // Another copy of the same episode, such as a dub, shows nothing new.
                if (std::any_of(compared.cbegin(),compared.cend(),[&](const Print *p) { return sameEpisode(*p,*other.print); })) continue;
                auto view = saved(other,edge,start);
                if (!view && !again && read < enough && readable(other.print->source)) {
                    ++read;
                    auto recording = other.print->source;
                    recording.start = startOf(recording.path);
                    if (const auto whole = look(recording,edge+other.later)) {
                        view = whole->brief();
                        library.save(recording,*view);
                    }
                }
                if (!view) continue;
                any = true;
                if (auto reference = linedUp(*mine,*view,edge,start,other.later)) {
                    reference->duration = other.print->source.duration;
                    references.append(*reference);
                    compared.append(other.print);
                }
            }
            result.compared &= any;
            // The others couldn't decide the last time. Its own picture alone says no more now.
            if (again && references.isEmpty()) continue;
            edge = exactEdge(*mine,edge,start,references,room,source.duration).value_or(edge);
        }
        if (stopped()) return std::nullopt;
        if (length(result.span) <= 0) result.span = again ? place.exact : found.span;
        return result;
    }
private:
    const std::atomic_uint &generation;
    unsigned request;
    const QStringList &files;
    QDeadlineTimer deadline{300000};
};

// What the segments next to one leave it. They come in order.
static Span roomFor(const QList<Search::Found> &segments, int which) {
    QList<Span> spans;
    for (const auto &found : segments) spans.append(found.span);
    return roomFor(spans,which);
}
// Where a segment starts and ends by its picture. Another segment can be found later where this one had grown to, or an
// earlier start of this one than when it was compared. Then that edge is the one by the sound again.
static Span fitted(Span exact, Span sound, Span room) {
    if (!exact.second) return exact;
    if (exact.first < qMin(room.first,sound.first-early) || exact.first > sound.first+late) exact.first = sound.first;
    if (exact.second > qMax(room.second,sound.second+late)) exact.second = sound.second;
    return exact;
}

static QList<Segment> describe(const Search &search, const Recording &source) {
    QList<Segment> segments;
    const auto all = search.segments(true);
    for (int i = 0; i < all.size(); ++i) {
        const auto &found = all[i];
        const auto exact = fitted(found.theme->member(source)->places[found.place].exact,found.span,roomFor(all,i));
        // The edges of the file are known without the picture, so an intro at its start is exact at once.
        const auto start = fileEdge(found.span.first,source.duration), end = fileEdge(found.span.second,source.duration);
        const auto known = exact.second ? exact : found.span;
        const Span span{start.value_or(known.first),end.value_or(known.second)};
        segments.append({span,kindOf(found.span,source.duration),start || span.first!=found.span.first,end || span.second!=found.span.second});
    }
    separate(segments);
    return segments;
}

QList<Segment> analyze(const QString &path, Track track, double duration, const QStringList &files,
                       const QString &cache, const std::atomic_uint &generation, unsigned request, double start,
                       const std::function<void(const QList<Segment> &, bool settled)> &progress) {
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
            progress(describeNow(known),true);
        auto print = analysis.decode(source);
        // Without sound to compare, what is known stands.
        if (print.parts.isEmpty()) return describeNow(known);
        subject = print;
        library.save(subject);
    }
    Search search(library,subject,stopped);
    const auto report = [&](bool settled) { if (progress && !stopped()) progress(describeNow(search),settled); };
    report(false);
    library.add(subject);
    search.recognize();
    report(false);

    search.compareSaved();
    report(true);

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
        report(false);
    }
    library.save(subject);
    report(true);

    // The picture is compared once, and once more after a change of the rules. Without the other episodes, that waits until
    // they are there. New segments come first, because the saved ones have good times already.
    const auto segments = search.segments(true);
    for (const bool again : {false,true}) for (int i = 0; i < segments.size(); ++i) {
        const auto &found = segments[i];
        auto &place = found.theme->members[found.theme->member(source)-found.theme->members.constData()].places[found.place];
        if (stopped()) break;
        const auto room = roomFor(segments,i);
        if (const auto exact = fitted(place.exact,found.span,room); exact != place.exact) {
            place.exact = exact;
            place.compared = false;
        }
        if (place.compared != again) continue;
        if (again && (place.rules >= edgeRules || (place.exact.first != found.span.first && place.exact.second != found.span.second))) continue;
        const auto exact = analysis.exact(subject,found,room,library);
        if (!exact) continue;
        place.exact = exact->span;
        place.compared = exact->compared;
        place.rules = edgeRules;
        library.save(*found.theme);
        report(false);
    }
    // A slow drive can use up the time. What the unread episodes could still change waits for the next try.
    const auto result = describeNow(search);
    // Nothing of it fits another file in its place. A deleted one or one on an unplugged drive can still be playing.
    const auto now = Recording::fromFile(path,track,duration);
    return generation.load()==request && (now.path.isEmpty() || source.sameFile(now)) ? result : QList<Segment>{};
}

void prepare(const QString &path, Track like, const QStringList &files, const QString &cache,
             const std::atomic_uint &generation, unsigned request) {
    const auto next = Analysis(generation,request,files).probe(path,like);
    analyze(path,next.track,next.duration,files,cache,generation,request,next.start);
}
}
