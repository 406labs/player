#include "SegmentPicture.h"
#include "SegmentRules.h"
#include <cmath>
#include <set>

namespace EpisodeAudio {
// Two pictures are the same up to this difference. Other files have other subtitles, colors and compression.
constexpr double same = 20;
// Up to this one on average, they are clearly the same. More can be a card with another text.
constexpr double clearlySame = 12;
static double difference(const char *a, const char *b, int size) {
    int sum = 0;
    for (int i = 0; i < size; ++i) sum += qAbs(int(uchar(a[i]))-int(uchar(b[i])));
    return double(sum)/size;
}
// The first frame at or after a time.
static int frameAt(const QList<double> &times, double time) {
    return int(std::lower_bound(times.cbegin(),times.cend(),time)-times.cbegin());
}

View viewOf(Span span, const QList<double> &times, const QByteArray &frames) {
    constexpr int large = View::size*viewScale*viewScale;
    View view{span,{},{},{}};
    // The times in a file can start over, such as in a recording. Only what comes after everything before it counts.
    QList<int> kept;
    for (int i = 0; i < qMin(times.size(),frames.size()/large); ++i) {
        if (kept.isEmpty() || times[i] > view.times.last()) { kept.append(i); view.times.append(times[i]); }
        // Of two frames at the same time, only the second one is seen.
        else if (times[i] == view.times.last() && kept.last() == i-1) kept.last() = i;
    }
    const int count = int(kept.size());
    const auto frame = [&](int i) { return frames.constData() + qsizetype(kept[i])*large; };
    QList<double> changes(count);
    for (int i = 1; i < count; ++i) changes[i] = difference(frame(i),frame(i-1),large);

    QList<View::Cut> cuts;
    for (int i = 1; i < count; ++i) {
        const double change = changes[i];
        if (change < 8 || view.times[i]-view.times[i-1] > .3) continue;
        // After a flash, the same shot goes on.
        const int before = frameAt(view.times,view.times[i]-.25), after = frameAt(view.times,view.times[i]+.25);
        if (after < count && difference(frame(i-1),frame(after),large) < .3*change) continue;
        if (difference(frame(before),frame(i),large) < .3*change) continue;
        // It has to stand out from the motion before and after it.
        QList<double> near;
        for (int k = qMax(1,i-3); k <= qMin(count-1,i+3); ++k) if (k != i) near.append(changes[k]);
        std::sort(near.begin(),near.end());
        if (near.isEmpty() || change >= 2*(near[near.size()/2]+1)) cuts.append({view.times[i],change});
    }
    // A small change right next to a big one belongs to it, such as a scene that moves in its last frame.
    for (int i = 0; i < cuts.size(); ++i) {
        const auto beside = [&](int k) {
            return k >= 0 && k < cuts.size() && qAbs(cuts[k].time-cuts[i].time) < .1 && cuts[k].amount > 2*cuts[i].amount;
        };
        if (!beside(i-1) && !beside(i+1)) view.cuts.append(cuts[i]);
    }

    view.frames.resize(qsizetype(count)*View::size);
    for (int i = 0; i < count; ++i)
        for (int row = 0; row < View::rows; ++row)
            for (int column = 0; column < View::columns; ++column) {
                int sum = 0;
                for (int y = 0; y < viewScale; ++y)
                    for (int x = 0; x < viewScale; ++x)
                        sum += uchar(frame(i)[(row*viewScale+y)*View::columns*viewScale + column*viewScale+x]);
                view.frames[qsizetype(i)*View::size + row*View::columns+column] = char(sum/(viewScale*viewScale));
            }
    return view;
}

View View::brief() const {
    std::set<int> kept;
    for (double time = std::ceil(span.first*2)/2; time <= span.second; time += .5)
        if (const int i = frameAt(times,time+1e-6)-1; i >= 0 && time-times[i] < .2) kept.insert(i);
    for (const auto &cut : cuts) {
        const int first = frameAt(times,cut.time-.001);
        for (int i : {first-1,first}) if (i >= 0 && i < times.size()) kept.insert(i);
    }
    View view{span,cuts,{},{}};
    for (const int i : kept) {
        view.times.append(times[i]);
        view.frames.append(frames.constData()+qsizetype(i)*size,size);
    }
    return view;
}

View View::joined(const View &other) const {
    View view{{qMin(span.first,other.span.first),qMax(span.second,other.span.second)},cuts,{},{}};
    // The same time, up to a rounding error.
    constexpr double equal = .001;
    int mine = 0, theirs = 0;
    while (mine < times.size() || theirs < other.times.size()) {
        const bool first = theirs == other.times.size() || (mine < times.size() && times[mine] <= other.times[theirs]);
        const View &from = first ? *this : other;
        const int i = first ? mine++ : theirs++;
        if (!view.times.isEmpty() && from.times[i]-view.times.last() < equal) continue;
        view.times.append(from.times[i]);
        view.frames.append(from.frames.constData()+qsizetype(i)*size,size);
    }
    for (const auto &cut : other.cuts)
        if (std::none_of(cuts.cbegin(),cuts.cend(),[&](const Cut &c) { return qAbs(c.time-cut.time) < equal; })) view.cuts.append(cut);
    std::sort(view.cuts.begin(),view.cuts.end(),[](const Cut &a, const Cut &b) { return a.time < b.time; });
    return view;
}

// A frame is compared with the one that is shown at most this much later.
constexpr double rounding = .021;
// How different the pictures of two episodes are, on average, during a stretch of the first one. Nothing when most of its
// frames are left out.
static std::optional<double> difference(const View &mine, const View &other, double later, Span stretch, const QList<Span> &without = {}) {
    double sum = 0;
    int count = 0, left = 0;
    for (int i = frameAt(other.times,stretch.first+later); i < other.times.size() && other.times[i] <= stretch.second+later; ++i) {
        const double time = other.times[i]-later;
        const int shown = frameAt(mine.times,time+rounding)-1;
        if (shown < 0 || time-mine.times[shown] > .2) continue;
        if (std::any_of(without.cbegin(),without.cend(),[&](Span s) { return time >= s.first && time < s.second; })) { ++left; continue; }
        sum += difference(other.frames.constData()+qsizetype(i)*View::size,mine.frames.constData()+qsizetype(shown)*View::size,View::size);
        ++count;
    }
    return count > left ? std::optional(sum/count) : std::nullopt;
}

std::optional<Reference> linedUp(const View &mine, View other, double edge, bool start, double later) {
    // Away from the edge, which the sound only gives roughly.
    const Span inside = start ? Span{edge+2.3,edge+6} : Span{edge-6,edge-2.3};
    // The sound of a file can be up to a second apart from its picture.
    constexpr int most = 60;
    double best = 1e9, least = 0, found = 0;
    for (int i = -most; i <= most; ++i) {
        const double shift = i*.02;
        const auto apart = difference(mine,other,later+shift,inside);
        if (!apart) continue;
        int together = 0;
        for (const auto &x : mine.cuts)
            for (const auto &y : other.cuts) together += qAbs(x.time+later+shift-y.time) <= .03;
        if (const double score = *apart-2*together+3*qAbs(shift); score < best) {
            best = score;
            least = *apart;
            found = later+shift;
        }
    }
    if (best == 1e9 || least > same) return std::nullopt;
    return Reference{std::move(other),found};
}

// The same cut can be a frame or two earlier or later in another episode, such as after a card that stays longer. In
// between, one of them shows what comes before the cut and the other one what comes after it. So few frames are saved that
// a single one like that makes the same picture look different. This is where that is, for the cuts of a stretch.
static QList<Span> betweenCuts(const View &mine, const Reference &other, Span stretch) {
    // Two frames at 24 a second, and the pictures are lined up in steps of .02.
    constexpr double close = .12;
    const auto nearest = [](const QList<View::Cut> &cuts, double time) {
        return std::min_element(cuts.cbegin(),cuts.cend(),[&](const View::Cut &a, const View::Cut &b) { return qAbs(a.time-time) < qAbs(b.time-time); });
    };
    // With another picture on both sides, it's another cut.
    const auto sameCut = [&](double here, double there) {
        const int a = frameAt(mine.times,here-.001), b = frameAt(other.view.times,there-.001);
        const auto alike = [&](int i, int k) {
            return i >= 0 && k >= 0 && i < mine.times.size() && k < other.view.times.size() &&
                   difference(mine.frames.constData()+qsizetype(i)*View::size,other.view.frames.constData()+qsizetype(k)*View::size,View::size) <= same;
        };
        return alike(a-1,b-1) || alike(a,b);
    };
    QList<Span> spans;
    for (const auto &cut : mine.cuts) {
        if (cut.time < stretch.first-.001 || cut.time > stretch.second+.001) continue;
        const auto found = nearest(other.view.cuts,cut.time+other.later);
        // In a fast scene, the next cut can be as close.
        if (found == other.view.cuts.cend() || nearest(mine.cuts,found->time-other.later)->time != cut.time) continue;
        const double there = found->time-other.later;
        if (qAbs(there-cut.time) <= close && sameCut(cut.time,found->time)) spans.append({qMin(there,cut.time-rounding),qMax(there,cut.time-.01)});
    }
    return spans;
}

// A dark picture proves nothing. Black frames are the same in all episodes, and scenes can start in the dark.
static bool dark(const View &mine, int frame) {
    static const QByteArray black(View::size,0);
    return difference(mine.frames.constData()+qsizetype(frame)*View::size,black.constData(),View::size) <= same;
}

// This much of the picture on each side of a cut shows whether a segment starts or ends there.
constexpr double beside = 1.5;

// How many frames another episode has in a stretch, whether all of them clearly show the same picture, and when the last one is.
// The text on a card can appear late, so a single frame with another picture is enough to tell them apart.
struct Shown { int frames = 0; bool same = false; double last = 0; };
static Shown shownIn(Span stretch, const View &mine, const Reference &other, const QList<Span> &without) {
    Shown shown;
    double sum = 0, most = 0;
    for (const double at : other.view.times) {
        const double time = at-other.later;
        if (time < stretch.first || time >= stretch.second) continue;
        const auto apart = difference(mine,other.view,other.later,{time-.001,time+.001},without);
        if (!apart) continue;
        ++shown.frames;
        sum += *apart;
        most = qMax(most,*apart);
        shown.last = time;
    }
    shown.same = shown.frames && most <= same && sum/shown.frames <= clearlySame;
    return shown;
}

// Whether another episode clearly shows that a segment goes on past a cut: it has the same cut, and the same picture on
// both sides of it.
static bool goesOn(double cut, const View &mine, bool start, const Reference &other, double inside) {
    // Without this cut, where the frames in between do count. Cards that differ in their text only look the same without them.
    const Span outside = start ? Span{cut-beside,cut-.01} : Span{cut+.01,cut+beside};
    const int next = frameAt(mine.times,cut-.001)-start;
    if (inside > same || next < 0 || dark(mine,next) || betweenCuts(mine,other,{cut,cut}).isEmpty()) return false;
    return shownIn(outside,mine,other,betweenCuts(mine,other,outside)).same;
}

// How clearly a segment starts or ends at a cut: the picture is the same as in the others on its inside, and another one
// on its outside. right is less when a part of the inside is different too, as next to the right cut. One episode can be
// enough, but not when more of them show that the segment goes on. The ones that show neither don't speak against it.
struct Clear { double cut = 0, right = 0; };
constexpr double clearEnough = .25;
static Clear clearAt(double time, const View &mine, bool start, const QList<Reference> &others) {
    Clear clear;
    int count = 0, with = 0, against = 0;
    for (const auto &other : others) {
        const Span before{time-beside,time-.01}, after{time-.01,time+beside};
        // Other cuts on the inside do count when they are elsewhere. That tells the right cut from the ones next to it.
        const auto inside = difference(mine,other.view,other.later,start ? after : before,betweenCuts(mine,other,{time,time}));
        const auto outside = difference(mine,other.view,other.later,start ? before : after);
        if (!inside || !outside) continue;
        ++count;
        if (goesOn(time,mine,start,other,*inside)) { ++against; continue; }
        if (*outside < same || *outside < 2**inside) continue;
        ++with;
        const bool both = std::any_of(other.view.cuts.cbegin(),other.view.cuts.cend(),[&](const View::Cut &c) {
            return qAbs(c.time-time-other.later) <= .05;
        });
        const double points = (both ? 1 : .5)*qMin(1.,(*outside-*inside)/30);
        clear.cut += points;
        clear.right += points*(1-*inside / *outside);
    }
    return count && against <= with ? Clear{clear.cut/count,clear.right/count} : Clear{};
}

// Whether the picture moves. A still one proves nothing either: the card with an episode's title is the same in all of them but
// for its text.
constexpr double moving = 5;
static bool moves(const View &mine, Span during) {
    for (int a = frameAt(mine.times,during.first); a < mine.times.size(); ++a) {
        const int b = frameAt(mine.times,mine.times[a]+.2);
        if (b >= mine.times.size() || mine.times[b] >= during.second-.001) break;
        // Another still picture is no movement either.
        if (mine.times[b]-mine.times[a] > .5 || std::any_of(mine.cuts.cbegin(),mine.cuts.cend(),[&](const View::Cut &c) {
            return c.time > mine.times[a]+.001 && c.time < mine.times[b]+.001;
        })) continue;
        if (difference(mine.frames.constData()+qsizetype(a)*View::size,mine.frames.constData()+qsizetype(b)*View::size,View::size) >= moving) return true;
    }
    return false;
}

// Whether the file of another episode is over at a cut. It can also stop a little before it, on a picture that stays the
// same until then.
static bool overAt(double cut, const View &mine, const Reference &other) {
    constexpr double close = .5;
    const double end = other.duration-other.later, apart = qAbs(end-cut);
    if (apart > close || std::any_of(mine.cuts.cbegin(),mine.cuts.cend(),[&](const View::Cut &c) { return qAbs(c.time-end) < apart; })) return false;
    const auto before = [&](double time) { return qMax(0,frameAt(mine.times,time-.001)-1); };
    const int last = before(cut), then = before(qMin(cut,end));
    return !dark(mine,last) &&
           difference(mine.frames.constData()+qsizetype(last)*View::size,mine.frames.constData()+qsizetype(then)*View::size,View::size) < moving;
}

// The sound can also miss an edge by far. Then it's the cut further out up to which the segment goes on: its picture moves
// in every second, and it's the same in at least two other episodes. One alone can be a replay of the same scene.
// The sound also fades out early on a still card. What comes after it can't be compared when the other files are over by
// then, but two files that end right at the cut show that the segment does too. A file can also stop too early, such as an
// unfinished download, so no episode may go on with the same picture after the cut.
static std::optional<double> furtherEdge(const View &mine, double edge, bool start, const QList<Reference> &others, Span room) {
    // Whether there is enough of the picture on the outside of a cut.
    const auto reaches = [&](Span span, double cut) { return start ? span.first <= qMax(0.,cut-beside) : span.second >= cut+beside; };
    std::optional<double> found;
    for (const auto &cut : mine.cuts) {
        if ((cut.time < edge) != start || cut.time < room.first || cut.time > room.second || !reaches(mine.span,cut.time)) continue;
        // The last one of them is the edge: the first at the start, and the last at the end.
        if (start && found) break;
        const Span stretch = start ? Span{cut.time,edge} : Span{edge,cut.time-.01};
        const int seconds = qMax(1,qRound(length(stretch)));
        QList<Span> parts;
        // From the outside in, so a still picture at the far end has a second of its own.
        for (int i = 0; i < seconds; ++i)
            parts.append(start ? Span{stretch.first+i,i+1 == seconds ? stretch.second : stretch.first+i+1}
                               : Span{i+1 == seconds ? stretch.first : stretch.second-i-1,stretch.second-i});
        QList<Reference> agreeing;
        int over = 0;
        bool another = false, longer = false;
        for (const auto &other : others) {
            const auto between = betweenCuts(mine,other,{qMin(edge,cut.time),qMax(edge,cut.time)});
            int alike = 0;
            for (const auto &part : std::as_const(parts))
                if (const auto apart = difference(mine,other.view,other.later,part,between)) {
                    if (*apart <= same) ++alike;
                    else another = true;
                }
            if (alike < seconds) continue;
            if (reaches(other.view.span,cut.time+other.later)) agreeing.append(other);
            over += overAt(cut.time,mine,other);
            const auto after = difference(mine,other.view,other.later,{cut.time+.05,cut.time+beside});
            longer |= after && *after <= same && !dark(mine,frameAt(mine.times,cut.time-.001));
        }
        // An episode with another picture counts even when it doesn't reach the cut.
        if (another) continue;
        if ((over >= 2 && !longer) || (agreeing.size() >= 2 && clearAt(cut.time,mine,start,agreeing).cut >= clearEnough &&
                                       std::all_of(parts.cbegin(),parts.cend(),[&](Span part) { return moves(mine,part); }))) found = cut.time;
    }
    return found;
}

// Whether a later frame still shows the same picture, or a darker one while it fades out. Real fades stay below 1.5. The scenes
// in the dark don't, although they are close to black.
static bool fades(const View &mine, int from, int to) {
    const auto pixel = [&](int frame, int i) { return double(uchar(mine.frames[qsizetype(frame)*View::size+i])); };
    double both = 0, first = 0, apart = 0;
    for (int i = 0; i < View::size; ++i) {
        both += pixel(from,i)*pixel(to,i);
        first += pixel(from,i)*pixel(from,i);
    }
    const double light = first > 0 ? qMin(1.,both/first) : 0;
    for (int i = 0; i < View::size; ++i) apart += qAbs(pixel(to,i)-light*pixel(from,i));
    return apart/View::size < 2;
}

// The credits can go on without music, such as on the logos of the studios. There is no cut at the end of a file, so they
// go on until then when another episode clearly shows the same picture, and no other one shows something else.
static bool untilFileEnd(const View &mine, double edge, const QList<Reference> &others, double duration) {
    if (mine.span.second < duration-.05) return false;
    double reached = edge, compared = edge, differs = duration;
    for (const auto &other : others) {
        const double over = qMin(duration,other.duration-other.later);
        const auto between = betweenCuts(mine,other,{edge,over});
        for (double from = edge, next; from < over; from = next) {
            next = qMin(from+1,over);
            const auto shown = shownIn({from,next},mine,other,between);
            if (shown.frames && !shown.same) differs = qMin(differs,from);
            if (!shown.same) break;
            reached = qMax(reached,next);
            compared = qMax(compared,shown.last);
        }
    }
    reached = qMin(reached,differs);
    if (reached <= edge || fileEdge(reached,duration) != duration) return false;
    // The other files can be over a little sooner. Then the rest is the same picture or black, and no scene after the credits.
    const int last = frameAt(mine.times,qMin(compared,differs)+rounding)-1;
    for (int i = last+1; i < mine.times.size(); ++i) if (!fades(mine,last,i)) return false;
    return last >= 0;
}

std::optional<double> exactEdge(const View &mine, double edge, bool start, const QList<Reference> &others, Span room, double duration) {
    // Of the cuts near the edge, the one with the same picture on its inside and another one on its outside.
    std::optional<double> found;
    QList<double> possible;
    double best = 0;
    for (const auto &cut : mine.cuts) {
        if (cut.time < edge-early || cut.time > edge+late) continue;
        const auto clear = clearAt(cut.time,mine,start,others);
        if (clear.cut < clearEnough) continue;
        possible.append(cut.time);
        if (clear.right <= best) continue;
        best = clear.right;
        found = cut.time;
    }
    // From there outwards, as long as the pictures in between are the same too.
    const int outwards = start ? -1 : 1;
    for (int i = found ? int(possible.indexOf(*found))+outwards : -1; i >= 0 && i < possible.size(); i += outwards) {
        double sum = 0;
        int count = 0;
        const Span stretch{qMin(*found,possible[i]),qMax(*found,possible[i])};
        for (const auto &other : others) {
            const auto apart = difference(mine,other.view,other.later,shifted(stretch,-.01),betweenCuts(mine,other,stretch));
            if (!apart) continue;
            sum += *apart;
            ++count;
        }
        if (!count || sum/count > same) break;
        found = possible[i];
    }
    // Other episodes that could be compared decide alone. In two shows, the only big cut was in the middle of the opening.
    if (!others.isEmpty()) {
        // What the sound has confirmed needs no proof from the picture.
        const double confirmed = start ? qMin(edge,found.value_or(edge)) : qMax(edge,found.value_or(edge));
        const auto further = furtherEdge(mine,confirmed,start,others,room);
        if (!start && duration <= room.second && untilFileEnd(mine,further.value_or(confirmed),others,duration)) return duration;
        return further ? further : found;
    }
    // Without them, it's the only big cut near the edge. The sound is late more often than early.
    double biggest = 0;
    const auto near = [&](const View::Cut &c) { return c.amount >= 20 && c.time >= edge-3 && c.time <= edge+(start ? .4 : 1.2); };
    for (const auto &cut : mine.cuts) if (near(cut)) biggest = qMax(biggest,cut.amount);
    for (const auto &cut : mine.cuts) {
        if (!near(cut) || cut.amount < biggest/2) continue;
        if (found) return std::nullopt;
        found = cut.time;
    }
    return found;
}
}
