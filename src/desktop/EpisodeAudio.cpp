#include "FingerprintLibrary.h"
#include "MediaExtraction.h"
#include "MediaProcess.h"
#include <QBuffer>
#include <QCryptographicHash>
#include <QDeadlineTimer>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <cmath>

namespace EpisodeAudio {
bool Theme::extends(const Theme &shorter) const {
    for (const auto &full : members)
        for (const auto &part : shorter.members)
            if (full.sameFile(part) && encloses(full.interval,part.interval)) return true;
    return false;
}

Span Theme::match(const Window &current, bool ending, bool within) const {
    const auto &source = current.source;
    const auto &reference = members.first();
    for (const auto &m : members) {
        if (m.hash != source.hash) continue;
        const auto s = shifted(m.interval,current.offset-scanStart(ending,m.duration));
        return source.valid(s,ending) ? s : Span{};
    }
    auto forward = matches(current.words,words,ending,current.end(),reference.duration-offset);
    // The template is a crop, so its midpoint is not the middle of the episode.
    auto reverse = matches(words,current.words,ending,ending ? reference.duration-offset : 0,current.end());
    const auto known = shifted(reference.interval,-offset);
    Span result;
    const bool reciprocal = forward.size()==1 && reverse.size()==1 && agrees(reverse[0].span,known) &&
                            qAbs(length(forward[0].span)-length(known)) <= 3;
    if (reciprocal) {
        result = forward[0].span;
    } else {
        result = confirmed(current.words,words,known,ending);
        if (!result.second) return {};
        for (const auto &m : std::as_const(forward))
            if ((m.span.first < result.first-3 || m.span.second > result.second+3) && !(within && contains(m.span,result))) return {};
    }
    result = shifted(result,current.offset);
    if (ending && qAbs(reference.interval.second-reference.duration) < .05) {
        if (qAbs(current.end()-current.words.size()*step-2*midpoint)>3) return {};
        if (qAbs(result.second-source.duration)<=3) result.second = source.duration;
        else if (!reciprocal || !forward[0].hasTrailingFootage) return {};
    }
    return source.valid(result,ending) ? result : Span{};
}

// A longer confirmed opening may supersede its inset only when the same
// recording actually participated in both templates.
struct Candidate {
    Theme *theme = nullptr;
    Span span, visual;
};
static Candidate lookup(Library &library, const Window &current, bool ending, bool *matched = nullptr, bool within = false) {
    QList<Candidate> candidates;
    for (auto &theme : library.themes) {
        if (current.words.isEmpty()) {
            for (const auto &m : std::as_const(theme.members)) {
                if (m.sameFile(current.source) && current.source.valid(m.interval,ending)) {
                    candidates.append(Candidate{&theme,m.interval,m.visual});
                    break;
                }
            }
        } else {
            const auto s = theme.match(current,ending,within);
            if (s.second) candidates.append(Candidate{&theme,s,{}});
        }
    }
    if (matched) *matched = !candidates.isEmpty();
    if (candidates.isEmpty()) return {};
    const auto best = *std::max_element(candidates.cbegin(),candidates.cend(),
        [](const Candidate &a,const Candidate &b){return length(a.span)<length(b.span);});
    for (const auto &m : std::as_const(candidates)) {
        if (agrees(m.span,best.span)) continue;
        if (ending || !encloses(best.span,m.span) || !best.theme->extends(*m.theme)) return {};
    }
    if (!ending && current.words.isEmpty() && length(best.span)<28)
        for (const auto &theme : std::as_const(library.themes))
            if (theme.extends(*best.theme)) return {};
    return best;
}

// Some releases change the speed by a few percent and keep the pitch. The
// fingerprint then drifts off any fixed alignment within seconds. Resample
// the words only when no theme matched at all, so an ambiguous native match
// stays rejected. A real change matches at adjacent speeds on one side of
// the original. A chance alignment does not.
static Candidate stretched(Library &library, const Window &current, bool ending) {
    QList<QPair<int,Candidate>> hits;
    for (int percent : {-5,-4,-3,-2,-1,1,2,3,4,5}) {
        const double factor = 1 + percent/100.;
        Window resampled{current.source,{},current.offset};
        resampled.source.hash.clear();
        resampled.source.duration = current.offset + current.end()/factor;
        for (int i = 0; qRound(i*factor) < current.words.size(); ++i)
            resampled.words.append(current.words[qRound(i*factor)]);
        auto hit = lookup(library,resampled,ending);
        if (!hit.theme) continue;
        auto original = [&](double t) { return current.offset + (t-current.offset)*factor; };
        hit.span = {original(hit.span.first),original(hit.span.second)};
        hits.append({percent,hit});
    }
    if (hits.size() < 2) return {};
    auto best = hits.first();
    bool adjacent = false;
    for (int i = 1; i < hits.size(); ++i) {
        adjacent |= hits[i].first-hits[i-1].first == 1;
        if (length(hits[i].second.span) > length(best.second.span)) best = hits[i];
    }
    for (const auto &h : std::as_const(hits))
        if ((h.first < 0) != (best.first < 0) || h.second.theme != best.second.theme ||
            !agrees(h.second.span,best.second.span)) return {};
    return adjacent && current.source.valid(best.second.span,ending) ? best.second : Candidate{};
}

struct Episode {
    QString series, id; // Empty when the name has no episode number.
};
static Episode episode(const QString &path) {
    static const QRegularExpression pattern(R"((?:[ ._-]s(\d{1,2})e(\d+)|[ ._-](\d{1,2})x(\d+)| - (\d+)|episode[ ._-]*(\d+)))",QRegularExpression::CaseInsensitiveOption);
    const auto name = QFileInfo(path).fileName();
    const auto m = pattern.match(name);
    if (!m.hasMatch()) return {};
    const auto title = name.left(m.capturedStart()).toLower();
    const auto season = m.captured(1)+m.captured(3);
    const int number = (m.captured(2)+m.captured(4)+m.captured(5)+m.captured(6)).toInt();
    // Releases spell the title differently. A bare number needs it to be unique.
    return {title+"|"+season,(season.isEmpty() ? title : QString::number(season.toInt()))+"|"+QString::number(number)};
}
// Another copy or dub of an episode shares its scenes, not just its themes.
static bool sameEpisode(const QString &a, const QString &b) {
    const auto id = episode(a).id;
    return !id.isEmpty() && id == episode(b).id;
}

struct Evidence {
    Window window;
    QList<Match> forward, reverse;
};

// A strong, unique match must hold in both directions. Otherwise require
// independent recordings to agree on a single interval.
class Consensus {
public:
    Consensus(const Window &primary,bool ending) : primary(primary), ending(ending) {}
    bool consider(const Window &ref) {
        const auto &s = ref.source;
        if (ref.words.isEmpty() || s.path == primary.source.path || sameEpisode(s.path,primary.source.path) ||
            s.hash == primary.source.hash || sameRecording(primary.words,ref.words)) return false;
        for (const auto &e : std::as_const(evidence))
            if (e.window.source.path == s.path || sameEpisode(e.window.source.path,s.path) || e.window.source.hash == s.hash ||
                sameRecording(e.window.words,ref.words)) return false;
        auto f = matches(primary.words,ref.words,ending,primary.end(),ref.end());
        if (f.isEmpty()) return false;
        auto r = matches(ref.words,primary.words,ending,ref.end(),primary.end());
        if (r.size()!=1 || !s.valid(shifted(r.first().span,ref.offset),ending)) return false;
        evidence.append(Evidence{ref,f,r});
        auto &latest = evidence.last();
        if (f.size()==1 && f.first().strong && r.first().strong) {
            bool unambiguous = true;
            for (const auto &e : std::as_const(evidence))
                for (auto m : e.forward) unambiguous &= agrees(m.span,f.first().span);
            if (unambiguous) return accept(f.first().span,latest,nullptr);
        }
        Span agreed;
        Evidence *left = nullptr, *right = nullptr;
        for (int i = 0; i < evidence.size(); ++i)
            for (int j = 0; j < i; ++j)
                for (auto a : std::as_const(evidence[i].forward))
                    for (auto b : std::as_const(evidence[j].forward)) {
                        if (!agrees(a.span,b.span)) continue;
                        Span shared{qMax(a.span.first,b.span.first),qMin(a.span.second,b.span.second)};
                        if (left && !agrees(shared,agreed)) return false;
                        if (!left) { agreed = shared; left = &evidence[i]; right = &evidence[j]; }
                    }
        if (!left) return confirmSharedOpening();
        if (!ending && length(agreed)<28) recover(agreed,*left,*right);
        return accept(agreed,*left,right);
    }
    // Two episodes can also share the music right before an ending, or right after an opening, and then
    // match for longer. A near-perfect pair that every other match contains shows where the segment is.
    // Only a few more seconds count as that. Otherwise the pair may be just a piece of the segment.
    bool settle() {
        for (const auto &e : std::as_const(evidence)) {
            if (e.forward.size()!=1 || !e.forward.first().strong || !e.reverse.first().strong) continue;
            const auto pair = e.forward.first().span;
            const Span most{pair.first-15,pair.second+15};
            bool shared = true;
            for (const auto &other : std::as_const(evidence))
                for (const auto &m : other.forward) shared &= contains(m.span,pair) && contains(most,m.span);
            if (shared) return accept(pair,e,nullptr);
        }
        return false;
    }
    Theme learned;
private:
    const Window &primary;
    bool ending;
    QList<Evidence> evidence;

    // Two episodes can share a few extra seconds after the title sequence.
    // Require a third, independent alignment to establish the earlier cut.
    bool confirmSharedOpening() {
        if (ending || evidence.size()!=2) return false;
        auto &a = evidence[0], &b = evidence[1];
        if (a.forward.size()!=1 || b.forward.size()!=1) return false;
        const auto x = a.forward.first().span, y = b.forward.first().span;
        const Span common{qMax(x.first,y.first),qMin(x.second,y.second)};
        if (length(common)<40 || qAbs(x.first-y.first)>1 || qAbs(x.second-y.second)>6) return false;
        auto verify = [&](const Evidence &ref, const Evidence &other) {
            auto peer = matches(ref.window.words,other.window.words);
            if (peer.size()!=1) return Span{};
            const auto projected = confirmed(ref.window.words,primary.words,common);
            if (!ref.window.source.valid(projected,false) || !agrees(projected,peer.first().span) ||
                qAbs(projected.first-ref.reverse.first().span.first)>1) return Span{};
            return projected;
        };
        const auto inA = verify(a,b), inB = verify(b,a);
        if (!inA.second || !inB.second) return false;
        a.reverse.first().span = inA;
        b.reverse.first().span = inB;
        return accept(common,a,&b);
    }

    void recover(Span &part, Evidence &a, Evidence &b) const {
        auto ab = matches(a.window.words,b.window.words), ba = matches(b.window.words,a.window.words);
        if (ab.size()!=1 || ba.size()!=1 || !a.window.source.valid(ab[0].span,false) ||
            !b.window.source.valid(ba[0].span,false)) return;
        auto x = confirmed(primary.words,a.window.words,ab[0].span);
        auto y = confirmed(primary.words,b.window.words,ba[0].span);
        Span full{qMax(x.first,y.first),qMin(x.second,y.second)};
        if (!agrees(x,y) || !encloses(full,part) || !primary.source.valid(full,false)) return;
        for (const auto &e : evidence)
            for (auto m : e.forward)
                if (m.span.first < full.first-3 || m.span.second > full.second+3) return;
        part = full;
        a.reverse = ab;
        b.reverse = ba;
    }

    bool accept(Span relative, const Evidence &a, const Evidence *b) {
        auto source = primary.source;
        source.interval = shifted(relative,primary.offset);
        if (!source.valid(source.interval,ending)) return false;
        const int first = qMax(0,int(std::floor((relative.first-midpoint-15)/step)));
        const int last = qMin<int>(primary.words.size(),int(std::ceil((relative.second-midpoint+15)/step)));
        if (last-first <= 180) return false;
        learned.words = primary.words.mid(first,last-first);
        learned.offset = primary.offset + first*step;
        learned.required = b ? 3 : 2;
        learned.members = {source};
        for (const auto *ref : {&a,b}) {
            if (!ref) continue;
            auto r = ref->window.source;
            r.interval = shifted(ref->reverse.first().span,ref->window.offset);
            learned.members.append(r);
        }
        return true;
    }
};

class Analysis {
public:
    Analysis(const std::atomic_uint &generation, unsigned request, QStringList local, const QStringList &files)
        : generation(generation), request(request), local(std::move(local)), files(files) {}
    bool stopped() const { return generation.load()!=request || deadline.hasExpired(); }

    QByteArray run(const QString &program, const QStringList &args, qint64 timeout = 60000) const {
        if (stopped() || timeout <= 0) return {};
        MediaProcess process;
        process.setStandardErrorFile(MediaProcess::nullDevice());
        process.start(program,args);
        if (!process.waitForStarted(3000)) return {};
        QDeadlineTimer limit(timeout);
        while (!stopped() && !limit.hasExpired()) {
            if (process.waitForFinished(100) || process.state()==QProcess::NotRunning) {
                if (!stopped() && process.exitCode()==0 && process.exitStatus()==QProcess::NormalExit)
                    return process.readAllStandardOutput();
                return {};
            }
        }
        process.kill();
        process.waitForFinished();
        return {};
    }

    Recording probe(const QString &path, const Track &requested) const {
        const auto doc = QJsonDocument::fromJson(run("ffprobe",{"-v","error","-protocol_whitelist","file,pipe",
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

    Window decode(Recording r, const Library &library, bool ending) const {
        if (r.path.isEmpty() || r.track.stream<0 || stopped()) return {};
        auto saved = library.cached(r);
        if (!saved.words.isEmpty()) return saved;
        const double offset = scanStart(ending,r.duration);
        const auto read = [&](const QString &filters) {
            return run("ffmpeg",QStringList{"-v","error","-nostdin","-threads","1","-protocol_whitelist","file,pipe"} +
                MediaExtraction::timedAudio({"-i",r.path,"-map","0:"+QString::number(r.track.stream)},r.start,11025,
                                            offset,ending ? 600 : 900,filters) + QStringList{"pipe:1"});
        };
        auto pcm = read({});
        // Sound that is inverted in one channel is only in the difference.
        if (QBuffer mono(&pcm); mono.open(QIODevice::ReadOnly) && !pcm.isEmpty() && MediaExtraction::faint(mono)) {
            auto difference = read(MediaExtraction::difference(11025));
            QBuffer other(&difference);
            if (mono.seek(0) && other.open(QIODevice::ReadOnly) && MediaExtraction::cancelled(mono,other)) {
                mono.close();
                other.close();
                pcm.swap(difference);
            }
        }
        if (pcm.isEmpty() || stopped()) return {};
        auto words = fingerprint(pcm);
        if (words.size()<=180 || stopped() || !r.sameFile(Recording::fromFile(r.path,r.track,r.duration))) return {};
        auto raw = QByteArray::fromRawData(reinterpret_cast<const char *>(words.constData()),words.size()*4);
        r.hash = QCryptographicHash::hash(raw,QCryptographicHash::Sha256).toHex();
        return {r,words,offset};
    }

    void refine(Recording &target, const QList<Recording> &members) const {
        const auto interval = target.interval;
        if (length(interval)<28 || length(interval)>=40) return;
        // Only decode a live neighbor, never a path supplied by an imported cache.
        for (const auto &ref : members) {
            const auto name = QFileInfo(ref.path).fileName();
            if (ref.path==target.path || !files.contains(name) ||
                QFileInfo(QFileInfo(target.path).dir(),name).canonicalFilePath()!=ref.path ||
                !ref.sameFile(Recording::fromFile(ref.path,ref.track,ref.duration))) continue;
            QDeadlineTimer budget(5000);
            auto frames = [&](const QString &file,double time) {
                if (time<3) return QByteArray{};
                return run("ffmpeg",{"-v","error","-nostdin","-threads","1","-ss",QString::number(time-3,'f',6),
                    "-protocol_whitelist","file,pipe","-i",file,"-map","0:V:0","-t","6","-vf",
                    "fps=8,scale=24:16:flags=area,format=gray","-threads","1","-f","rawvideo","pipe:1"},budget.remainingTime());
            };
            auto adjust = [&](double time,double other,bool start) {
                auto a = frames(target.path,time);
                if (a.isEmpty()) return time;
                return time + visualCorrection(a,frames(ref.path,other),start);
            };
            Span visual{adjust(interval.first,ref.interval.first,true),adjust(interval.second,ref.interval.second,false)};
            if (target.valid(visual,false) && visual!=interval) target.visual = visual;
            return;
        }
    }

    Recording detect(const Recording &source, const QString &cache, bool ending) {
        Library library(cache,ending);
        Window current{source,{},scanStart(ending,source.duration)};
        auto known = lookup(library,current,ending);
        if (known.theme) {
            Library::touch(known.theme->file);
            auto r = source;
            r.interval = known.span;
            if (r.valid(known.visual,ending) && agrees(known.visual,r.interval)) r.visual = known.visual;
            return r;
        }
        current = decode(source,library,ending);
        if (current.words.isEmpty() || stopped()) return {};
        bool matched = false;
        auto hit = lookup(library,current,ending,&matched);
        if (!matched) hit = stretched(library,current,ending);
        const auto recognized = [&](const Candidate &known) {
            auto r = current.source;
            r.interval = known.span;
            if (!ending) refine(r,known.theme->members);
            if (!stopped()) library.save(*known.theme,{r});
            return r;
        };
        if (hit.theme) return recognized(hit);
        library.remember(current);
        Consensus consensus(current,ending);
        // A file can have several tracks in the cache, and only one may match.
        QSet<QString> tried;
        auto id = [](const Recording &r) { return QString::number(r.track.stream)+"|"+r.path; };
        auto finish = [&]() {
            auto &theme = consensus.learned;
            auto r = theme.members.first();
            if (!ending) refine(r,theme.members);
            theme.members.first() = r;
            // A strong pair can settle a third, previously unmatched
            // observation. Attach it without promoting it to founding evidence.
            if (!stopped() && !cache.isEmpty()) {
                library.themes.append(theme);
                auto &learned = library.themes.last();
                for (const auto &file : library.observations()) {
                    if (stopped()) return Recording{};
                    auto other = library.read(file);
                    if (other.words.isEmpty() || std::any_of(learned.members.cbegin(),learned.members.cend(),
                        [&](const Recording &m){return m.sameFile(other.source);})) continue;
                    if (!learned.match(other,ending).second) continue;
                    const auto candidate = lookup(library,other,ending);
                    if (candidate.theme != &learned) continue;
                    other.source.interval = candidate.span;
                    learned.members.append(other.source);
                }
                if (!stopped()) library.save(learned,{});
            }
            return r;
        };
        for (const auto &file : library.observations()) {
            if (stopped()) return {};
            const auto ref = library.read(file);
            if (ref.words.isEmpty()) continue;
            tried.insert(id(ref.source));
            if (consensus.consider(ref)) return finish();
        }
        for (const auto &path : std::as_const(local)) {
            if (stopped()) return {};
            if (!metadata.contains(path)) metadata.insert(path,probe(path,source.track));
            const auto ref = metadata.value(path);
            if (ref.path.isEmpty() || tried.contains(id(ref)) || !ref.usable(ending)) continue;
            auto window = decode(ref,library,ending);
            if (stopped()) return {};
            if (consensus.consider(window)) return finish();
            library.remember(window);
        }
        if (stopped()) return {};
        // Nothing agrees on both edges. Look for what the longer matches contain. A theme learned from a
        // shorter ending must not cut a longer one that a nearby episode has too.
        const auto part = lookup(library,current,ending,nullptr,true);
        if (consensus.settle() && length(consensus.learned.members.first().interval) > length(part.span)+3) return finish();
        return part.theme ? recognized(part) : Recording{};
    }
private:
    const std::atomic_uint &generation;
    unsigned request;
    QStringList local;
    const QStringList &files;
    QHash<QString,Recording> metadata;
    QDeadlineTimer deadline{120000};
};

Result analyze(const QString &path, Track track, double duration, const QStringList &files,
               const QString &cache, const std::atomic_uint &generation, unsigned request, int kinds, double start) {
    if (generation.load()!=request || !std::isfinite(duration) || duration<100) return {};
    auto source = Recording::fromFile(path,track,duration);
    source.start = start;
    if (source.path.isEmpty()) return {};
    const QFileInfo current(path);
    const int index = files.indexOf(current.fileName());
    QStringList nearby;
    const auto series = episode(path).series;
    for (int delta=1; index>=0 && delta<files.size() && nearby.size()<3; ++delta) {
        for (int other : {index-delta,index+delta}) {
            if (other<0 || other>=files.size() || episode(files[other]).series!=series ||
                sameEpisode(files[other],path)) continue;
            auto ref = QFileInfo(current.dir(),files[other]).canonicalFilePath();
            if (!ref.isEmpty() && ref!=source.path && !nearby.contains(ref)) nearby.append(ref);
        }
    }
    Analysis analysis(generation,request,nearby,files);
    Result result;
    if (kinds & 1) {
        auto r = analysis.detect(source,cache,false);
        result.opening = r.visual.second ? r.visual : r.interval;
        if (result.opening.second) result.offerStart = result.opening.first==r.interval.first ?
            qMax(0.,r.interval.first-midpoint) : result.opening.first;
    }
    if ((kinds & 2) && !analysis.stopped()) result.ending = analysis.detect(source,cache,true).interval;
    return generation.load()==request && source.sameFile(Recording::fromFile(path,track,duration)) ? result : Result{};
}
}
