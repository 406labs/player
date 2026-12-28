#include "SegmentPicture.h"
#include <cmath>
#include <set>

namespace EpisodeAudio {
// Two pictures are the same up to this difference. Other files have other subtitles, colors and compression.
constexpr double same = 20;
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

// How different the pictures of two episodes are, on average, during a stretch of the first one.
static std::optional<double> difference(const View &mine, const View &other, double later, Span stretch) {
    double sum = 0;
    int count = 0;
    for (int i = frameAt(other.times,stretch.first+later); i < other.times.size() && other.times[i] <= stretch.second+later; ++i) {
        const double time = other.times[i]-later;
        const int shown = frameAt(mine.times,time+.021)-1;
        if (shown < 0 || time-mine.times[shown] > .2) continue;
        sum += difference(other.frames.constData()+qsizetype(i)*View::size,mine.frames.constData()+qsizetype(shown)*View::size,View::size);
        ++count;
    }
    return count ? std::optional(sum/count) : std::nullopt;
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

std::optional<double> exactEdge(const View &mine, double edge, bool start, const QList<Reference> &others) {
    // Of the cuts near the edge, the one with the same picture on its inside and another one on its outside.
    std::optional<double> found;
    QList<double> possible;
    double best = 0;
    for (const auto &cut : mine.cuts) {
        if (cut.time < edge-3.5 || cut.time > edge+2.2) continue;
        double clear = 0, sum = 0;
        int count = 0;
        for (const auto &other : others) {
            const auto before = difference(mine,other.view,other.later,{cut.time-1.5,cut.time-.01});
            const auto after = difference(mine,other.view,other.later,{cut.time-.01,cut.time+1.5});
            const auto inside = start ? after : before;
            const auto outside = start ? before : after;
            if (!inside || !outside) continue;
            ++count;
            if (*outside < same || *outside < 2**inside) continue;
            const bool both = std::any_of(other.view.cuts.cbegin(),other.view.cuts.cend(),[&](const View::Cut &c) {
                return qAbs(c.time-cut.time-other.later) <= .05;
            });
            const double points = (both ? 1 : .5)*qMin(1.,(*outside-*inside)/30);
            clear += points;
            // Next to the right cut, a part of the inside is different too.
            sum += points*(1-*inside / *outside);
        }
        if (!count || clear/count < .25) continue;
        possible.append(cut.time);
        if (sum/count <= best) continue;
        best = sum/count;
        found = cut.time;
    }
    // From there outwards, as long as the pictures in between are the same too.
    const int outwards = start ? -1 : 1;
    for (int i = found ? int(possible.indexOf(*found))+outwards : -1; i >= 0 && i < possible.size(); i += outwards) {
        double sum = 0;
        int count = 0;
        for (const auto &other : others) {
            const auto apart = difference(mine,other.view,other.later,{qMin(*found,possible[i])-.01,qMax(*found,possible[i])-.01});
            if (!apart) continue;
            sum += *apart;
            ++count;
        }
        if (!count || sum/count > same) break;
        found = possible[i];
    }
    // Other episodes that could be compared decide alone. In two shows, the only big cut was in the middle of the opening.
    if (!others.isEmpty()) return found;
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
