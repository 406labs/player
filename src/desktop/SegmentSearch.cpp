#include "SegmentSearch.h"
#include <QSet>
#include <algorithm>
#include <cmath>
#include <optional>

namespace EpisodeAudio {
constexpr double around = 15; // Seconds of sound kept on each side of a theme.
constexpr double edge = 3;    // How far apart two finds of the same edge can be.

static double overlap(Span a, Span b) { return qMin(a.second,b.second)-qMax(a.first,b.first); }
static bool inside(Span part, Span whole) {
    return part.first >= whole.first-edge && part.second <= whole.second+edge;
}
// A stretch of a recording with some sound around it.
static Part cutOut(const Part &part, Span span) {
    const int first = qMax(0,int(std::floor((span.first-part.offset-midpoint-around)/step)));
    const int last = qMin<int>(int(part.words.size()),int(std::ceil((span.second-part.offset-midpoint+around)/step)));
    return {part.words.mid(first,qMax(0,last-first)),part.offset+first*step,part.last && last == part.words.size()};
}
static bool sameSound(const Print &a, const Print &b, bool (*same)(const Words &, const Words &)) {
    return a.source.sound() == b.source.sound() || (a.parts.size() == b.parts.size() &&
        std::equal(a.parts.cbegin(),a.parts.cend(),b.parts.cbegin(),[&](const Part &x, const Part &y) {
            return qAbs(x.offset-y.offset) < 30 && same(x.words,y.words);
        }));
}
bool sameEpisode(const Print &a, const Print &b) {
    // The same number is enough, also when the sound differs. It can be a copy that was cut or sped up, and one that counts
    // twice can make a wrong break. Two seasons whose names don't tell them apart only lose a piece of evidence.
    const auto &x = a.source, &y = b.source;
    return x.path == y.path || (x.episode.known() && x.episode == y.episode) || sameSound(a,b,sameThroughout);
}

// Where a theme is in a recording. Nothing at all when the fingerprints don't cover the place where it would be.
static std::optional<QList<Place>> locate(const Theme &theme, const Print &print, bool sure) {
    const auto &source = print.source;
    const double seconds = length(theme.interval);
    QList<Place> places;
    const auto add = [&](const Place &p) {
        if (p.span.first < 0 || p.span.second > source.duration || length(p.span) <= 0) return;
        for (auto &old : places)
            if (overlap(old.span,p.span) > length(p.span)/2) {
                if (p.bits < old.bits) old = p;
                return;
            }
        places.append(p);
    };
    for (const auto &part : print.parts)
        for (const auto &s : shared(part,source.duration,theme.part,theme.duration(),qMax(shortest,seconds-2*edge),true)) {
            if (agrees(s.b,theme.interval)) add({s.a,s.bits,s.strong,{}});
            // It can be part of something longer, such as an opening with the same scene after it. Short music
            // is reused in longer pieces too, so this isn't enough for a short segment.
            else if (seconds >= longEnough && inside(theme.interval,s.b))
                add({shifted(theme.interval,s.a.first-s.b.first),s.bits,false,{}});
        }
    // Noise or speech over a known theme breaks the match, so allow more differences for it.
    const bool toEnd = qAbs(theme.interval.second-theme.duration()) < .05;
    if (places.isEmpty() && sure)
        for (const auto &part : print.parts) {
            const bool late = theme.interval.first >= theme.duration()/2;
            auto span = confirmed(part.words,theme.part.words,shifted(theme.interval,-theme.part.offset),late);
            if (!span.second) continue;
            span = shifted(span,part.offset);
            if (toEnd && qAbs(span.second-source.duration) > edge) continue;
            if (toEnd) span.second = source.duration;
            add({span,8,false,{}});
        }
    if (!places.isEmpty()) return places;
    const double expected = theme.interval.first/theme.duration()*source.duration;
    for (const auto &part : print.parts)
        if (expected >= part.offset && (part.last || expected+seconds <= part.time(int(part.words.size())))) return places;
    return std::nullopt;
}

Search::Search(Library &library, Print &subject, std::function<bool()> stopped)
    : library(library), subject(subject), stopped(std::move(stopped)) {
    // The same recording under another name is no second episode.
    if (subject.source.original.isEmpty())
        for (const auto &p : std::as_const(library.prints))
            if (!p.source.sameFile(subject.source) && sameSound(p,subject,sameRecording)) {
                if (p.source.sound() != subject.source.sound()) subject.source.original = p.source.sound();
                break;
            }
}

Recording Search::counted(const Recording &recording) const {
    if (distinct.isEmpty()) distinct.append(subject);
    auto it = which.constFind(recording.sound());
    if (it == which.cend()) {
        // A file can be saved in a theme before it's known to be a copy.
        const auto print = std::find_if(library.prints.cbegin(),library.prints.cend(),[&](const Print &p) {
            return p.source.hash == recording.sound() || p.source.sound() == recording.sound();
        });
        if (print == library.prints.cend()) return recording;
        const auto same = std::find_if(distinct.cbegin(),distinct.cend(),[&](const Print &p) { return sameEpisode(p,*print); });
        it = which.insert(recording.sound(),int(same-distinct.cbegin()));
        if (same == distinct.cend()) distinct.append(*print);
    }
    return distinct[*it].source;
}

bool Search::accepted(const Theme &theme, const Member &member, const Place &place, const Print *alike) const {
    // Copies and dubs of an episode vote as that one, so it counts once.
    QList<Vote> votes;
    const auto own = counted(member.source);
    QSet<QString> heard{member.source.sound()};
    const double at = place.span.first/member.source.duration;
    for (const auto &other : theme.members) {
        if (heard.contains(other.source.sound())) continue;
        heard.insert(other.source.sound());
        const auto source = counted(other.source);
        for (const auto &p : other.places)
            // Both were compared with the theme, not with each other, so the worse of the two counts.
            if (library.usable(other.source,p.span.first))
                votes.append({source.path,source.episode,true,place.strong && p.strong,
                              qMax(place.bits,p.bits),qAbs(p.span.first/other.source.duration-at)});
    }
    if (alike) {
        const auto source = counted(alike->source);
        votes.append({source.path,source.episode,true,false,place.bits,0});
    }
    for (const auto &w : theme.without) votes.append({{},counted({{},0,0,{},0,w.episode,w.sound}).episode});
    for (const auto &episode : expected) votes.append({{},episode});
    if (!recognized)
        for (const auto &p : std::as_const(library.prints)) if (!theme.checked(p.source)) votes.append({{},counted(p.source).episode});
    return EpisodeAudio::accepted(own.path,own.episode,kindOf(place.span,member.source.duration),length(theme.interval),votes);
}

bool Search::established(const Theme &theme) const {
    return std::any_of(theme.members.cbegin(),theme.members.cbegin()+qMin<qsizetype>(3,theme.members.size()),[&](const Member &m) {
        return accepted(theme,m,m.places.first());
    });
}

void Search::check(Theme &theme, const Print &print, bool sure) {
    if (theme.checked(print.source)) return;
    const auto places = locate(theme,print,sure);
    if (!places) return;
    if (places->isEmpty()) theme.without.append({print.source.sound(),print.source.episode});
    else theme.members.append({print.source,*places});
}

void Search::recognize() {
    for (auto &theme : library.themes) {
        if (stopped()) return;
        const auto known = theme.members.size()+theme.without.size();
        const bool sure = established(theme);
        check(theme,subject,sure);
        for (const auto &p : std::as_const(library.prints)) check(theme,p,sure);
        if (theme.members.size()+theme.without.size() != known) library.save(theme);
    }
    recognized = true;
    if (std::none_of(library.themes.cbegin(),library.themes.cend(),[&](const Theme &t) { return subjectIn(t); })) stretched();
}

// Some releases change the speed by a few percent and keep the pitch. The
// fingerprint then drifts off any fixed alignment within seconds. Resample
// the words only when no theme matched at all. A real change matches at
// adjacent speeds on one side of the original. A chance alignment does not.
void Search::stretched() {
    struct Hit { int percent; Place place; };
    for (auto &theme : library.themes) {
        if (stopped()) return;
        if (length(theme.interval) < longEnough || !established(theme)) continue;
        QList<Hit> hits;
        for (int percent : {-5,-4,-3,-2,-1,1,2,3,4,5}) {
            const double factor = 1 + percent/100.;
            Print resampled{subject.source,{},subject.complete,{}};
            resampled.source.duration /= factor;
            for (const auto &part : std::as_const(subject.parts)) {
                Part p{{},part.offset/factor,part.last};
                for (int i = 0; qRound(i*factor) < part.words.size(); ++i) p.words.append(part.words[qRound(i*factor)]);
                resampled.parts.append(p);
            }
            const auto places = locate(theme,resampled,true);
            if (!places || places->size() != 1) continue;
            auto place = places->first();
            place.span = {place.span.first*factor,place.span.second*factor};
            hits.append({percent,place});
        }
        if (hits.size() < 2) continue;
        const auto best = *std::max_element(hits.cbegin(),hits.cend(),[](const Hit &a, const Hit &b) {
            return length(a.place.span) < length(b.place.span);
        });
        bool adjacent = false, together = true;
        for (int i = 0; i < hits.size(); ++i) {
            adjacent |= i && hits[i].percent-hits[i-1].percent == 1;
            together &= (hits[i].percent < 0) == (best.percent < 0) && agrees(hits[i].place.span,best.place.span);
        }
        if (!adjacent || !together) continue;
        theme.without.removeIf([&](const Theme::Without &w) { return w.sound == subject.source.sound(); });
        theme.members.append({subject.source,{best.place}});
        library.save(theme);
    }
}

void Search::compare(const Print &other) {
    const auto &a = subject.source, &b = other.source;
    if (a.sameFile(b) || subject.compared.contains(b.sound()) || other.compared.contains(a.sound())) return;
    // Another copy or dub of an episode shares its scenes, not just its themes.
    if (sameEpisode(subject,other)) return;
    struct Pair { Shared shared; const Part *part; };
    QList<Pair> pairs;
    for (const auto &x : std::as_const(subject.parts))
        for (const auto &y : std::as_const(other.parts)) {
            for (const auto &s : shared(x,a.duration,y,b.duration,shortest)) pairs.append({s,&x});
            if (stopped()) return;
        }
    std::stable_sort(pairs.begin(),pairs.end(),[](const Pair &x, const Pair &y) { return length(x.shared.a) > length(y.shared.a); });
    for (const auto &pair : std::as_const(pairs)) {
        const auto &s = pair.shared;
        const auto *part = pair.part;
        // Neither could ever count.
        const bool brief = length(s.a) < longEnough;
        if (qAbs(s.a.first/a.duration-s.b.first/b.duration) > samePlace || (brief && s.bits > closeMatch)) continue;
        const bool known = std::any_of(library.themes.cbegin(),library.themes.cend(),[&](const Theme &t) {
            const auto *x = subjectIn(t), *y = t.member(b);
            if (!x || !y) return false;
            for (const auto &p : x->places)
                for (const auto &q : y->places) {
                    if (length(t.interval) >= longEnough ? inside(s.a,p.span) && inside(s.b,q.span)
                                                     : agrees(s.a,p.span) && agrees(s.b,q.span) && qMax(p.bits,q.bits) <= closeMatch) return true;
                }
            return false;
        });
        if (known) continue;
        const auto words = cutOut(*part,s.a);
        if (words.words.size() <= 180) continue;
        Theme theme{{},words,s.a,{{a,{{s.a,0,true,{}}}},{b,{{s.b,s.bits,s.strong,{}}}}},{}};
        // Either may contain it more than once.
        const Print *both[]{&subject,&other};
        for (int i : {0,1})
            for (const auto &p : locate(theme,*both[i],false).value_or(QList<Place>{}))
                if (overlap(p.span,theme.members[i].places.first().span) <= 0) theme.members[i].places.append(p);
        for (const auto &p : std::as_const(library.prints)) check(theme,p,false);
        library.themes.append(theme);
        library.save(library.themes.last());
        if (stopped()) return;
    }
    subject.compared.append(b.sound());
}

void Search::compareSaved() {
    QSet<QString> compared;
    bool enough = false;
    // Comparing doesn't change the list, only the themes.
    for (auto &print : library.prints) {
        if (stopped()) return;
        if (print.source.sameFile(subject.source)) continue;
        // An episode counts once, even with several tracks, copies or dubs. Those are all compared, as each can be the only
        // one that has the same sound as this one.
        const auto episode = counted(print.source).path;
        if (!compared.contains(episode)) {
            // The only other episode with the same ending can be farther away. The list has the nearest ones first.
            enough = enough || (compared.size() >= nearest && (distance(print.source.episode,subject.source.episode) > farthest || complete()));
            if (enough) continue;
            compared.insert(episode);
        }
        compare(print);
    }
}

// A file can be a member once for each of its audio tracks, and an episode for each of its copies.
int Search::episodes(const Theme &theme) const {
    QSet<QString> all;
    for (const auto &m : theme.members) {
        const auto source = counted(m.source);
        const auto &e = source.episode;
        all.insert(e.known() ? QString("%1.%2").arg(e.season).arg(e.number) : source.path);
    }
    return int(all.size());
}

// Another episode with this piece of the subject, and with a segment around it that starts and ends where whole does,
// whatever it sounds like. One more episode has to share that one. It can be in any of an episode's files, and one of the
// two can be an episode that the theme has already.
const Print *Search::alike(Span whole, const Theme &theme, const Found &piece) const {
    struct Other { const Print *print; Span span; QString episode; };
    QList<Other> others;
    QSet<QString> known, near;
    for (const auto &m : theme.members) known.insert(counted(m.source).path);
    for (const auto &print : std::as_const(library.prints)) {
        const auto &source = print.source;
        const auto *member = piece.theme->member(source);
        const auto episode = counted(source).path;
        if (!member || same(source,subject.source) || (near.size() == nearest && !near.contains(episode))) continue;
        const auto place = std::find_if(member->places.cbegin(),member->places.cend(),[&](const Place &p) {
            return qAbs(p.span.first/source.duration-piece.span.first/subject.source.duration) <= samePlace && library.usable(source,p.span.first);
        });
        if (place == member->places.cend()) continue;
        others.append({&print,shifted(whole,place->span.first-piece.span.first),episode});
        near.insert(episode);
    }
    const auto shares = [&](const Other &a, const Other &b) {
        const auto key = QString("%1 %2 %3 %4").arg(a.print->source.sound(),b.print->source.sound()).arg(a.span.first).arg(a.span.second);
        auto it = inCommon.constFind(key);
        if (it == inCommon.cend()) {
            QList<Shared> all;
            for (const auto &x : a.print->parts)
                for (const auto &y : b.print->parts)
                    all += shared(y,b.print->source.duration,cutOut(x,a.span),a.print->source.duration,length(whole)-2*edge,true);
            it = inCommon.insert(key,all);
        }
        return std::any_of(it->cbegin(),it->cend(),[&](const Shared &s) { return agrees(s.a,b.span) && agrees(s.b,a.span); });
    };
    for (int i = 0; i < others.size(); ++i)
        for (int k = i+1; k < others.size(); ++k) {
            const auto &a = others[i], &b = others[k];
            if (a.episode == b.episode || (known.contains(a.episode) && known.contains(b.episode)) || !shares(a,b)) continue;
            return known.contains(a.episode) ? b.print : a.print;
        }
    return nullptr;
}

QList<Search::Found> Search::segments(bool brief) const {
    QList<Found> found;
    for (auto &theme : library.themes) {
        const auto *member = subjectIn(theme);
        if (!member) continue;
        for (int i = 0; i < member->places.size(); ++i) {
            const auto &p = member->places[i];
            if (!brief && length(theme.interval) < longEnough) continue;
            if (!accepted(theme,*member,p)) continue;
            // The first member is what the others were compared with.
            const bool exact = member == &theme.members.first() ? std::any_of(theme.members.cbegin()+1,theme.members.cend(),
                [](const Member &m) { return m.places.first().strong; }) : p.strong;
            found.append({&theme,i,p.span,exact});
        }
    }
    const auto longestFirst = [](const Found &a, const Found &b) { return length(a.span) > length(b.span); };
    std::stable_sort(found.begin(),found.end(),longestFirst);
    // Two episodes can have other sound than the rest in a part of the opening, such as after the logos. The others then
    // show only a piece of what the two share. One other episode is no proof of the rest, as two can also share a scene
    // after the opening. But there the others stop at its end. So the rest counts when they go on for just as long as the
    // two, whatever they sound like.
    QList<Found> longer;
    for (auto &theme : library.themes) {
        const auto *member = subjectIn(theme);
        if (!member) continue;
        for (int i = 0; i < member->places.size(); ++i) {
            const auto &p = member->places[i];
            const Found *piece = nullptr;
            bool much = true;
            for (const auto &f : std::as_const(found)) {
                if (overlap(f.span,p.span) <= edge) continue;
                if (!piece) piece = &f;
                much &= inside(f.span,p.span) && length(f.span) < length(p.span)-around;
            }
            if (!piece || !much) continue;
            if (const auto *other = alike(p.span,theme,*piece); other && accepted(theme,*member,p,other)) longer.append({&theme,i,p.span,false});
        }
    }
    found.append(longer);
    std::stable_sort(found.begin(),found.end(),longestFirst);
    // Two finds of one segment can differ by a few seconds. The longer one can have some of the scene next to it,
    // with music that a few episodes share there, so a shorter one that more episodes share wins. One episode more
    // is enough only for a near-perfect match over a weaker one. Otherwise an episode that cuts its ending short
    // would cut it for the others. After an opening it's more often a sponsor card that only some episodes have,
    // so there the longer one has to be rare to lose, or be in just two episodes, which can share a scene instead.
    // A much shorter find is only a piece of the segment.
    QList<Found> kept;
    for (const auto &longest : std::as_const(found)) {
        if (std::any_of(kept.cbegin(),kept.cend(),[&](const Found &k) { return overlap(k.span,longest.span) > edge; })) continue;
        auto best = longest;
        for (const auto &f : std::as_const(found)) {
            if (!inside(f.span,longest.span) || length(f.span) < length(longest.span)-around) continue;
            const int with = episodes(*f.theme), more = with-episodes(*best.theme);
            if (kindOf(longest.span,subject.source.duration) == Kind::Intro ?
                with > 3*(with-more) || (with-more == 2 && more > 1) :
                more > 1 || (more == 1 && f.exact && !best.exact)) best = f;
        }
        kept.append(best);
    }
    // The longest find can miss the start of the segment, such as the logos of an opening, because only a few episodes
    // have all the rest of it in the same way. Another find has that part then: it overlaps the longest one and starts
    // before it. It counts when at least as many episodes share it, and most of those that have any of this. A scene
    // before a segment isn't in that many, but two episodes can always share one. What starts in another segment is no
    // part of this one. The end stays, as no segment in 18 shows needed the same there.
    const auto alone = kept;
    for (auto &k : kept) {
        const auto own = k.span;
        QList<const Found *> earlier;
        int most = 0;
        for (const auto &f : std::as_const(found)) {
            if (overlap(f.span,own) <= edge) continue;
            most = qMax(most,episodes(*f.theme));
            if (f.span.first < own.first-edge) earlier.append(&f);
        }
        for (const auto *f : std::as_const(earlier)) {
            const int with = episodes(*f->theme);
            if (with >= qMax(3,episodes(*k.theme)) && 2*with > most && std::none_of(alone.cbegin(),alone.cend(),[&](const Found &other) {
                return other.span != own && overlap(other.span,f->span) > edge;
            })) k.span.first = qMin(k.span.first,f->span.first);
        }
    }
    std::sort(kept.begin(),kept.end(),[](const Found &a, const Found &b) { return a.span.first < b.span.first; });
    return kept;
}

bool Search::complete() const {
    bool opening = false, ending = false;
    for (const auto &f : segments(false)) {
        opening |= kindOf(f.span,subject.source.duration) == Kind::Intro;
        ending |= kindOf(f.span,subject.source.duration) == Kind::Outro;
    }
    return opening && ending;
}

bool Search::undecided() const {
    const auto known = segments(false);
    // One other episode is enough to show it, but the two can also share the scene next to it.
    if (std::any_of(known.cbegin(),known.cend(),[&](const Found &f) {
        return episodes(*f.theme) == 2 && kindOf(f.span,subject.source.duration) != Kind::Break;
    })) return true;
    for (const auto &theme : std::as_const(library.themes))
        if (const auto *member = subjectIn(theme))
            for (const auto &p : member->places)
                if (length(theme.interval) >= longEnough && kindOf(p.span,subject.source.duration) != Kind::Break && !accepted(theme,*member,p) &&
                    // What other finds add to a segment doesn't settle the rest of it.
                    std::none_of(known.cbegin(),known.cend(),[&](const Found &f) { return inside(p.span,subjectIn(*f.theme)->places[f.place].span); })) return true;
    return false;
}
}
