#include "FingerprintMatch.h"
#include <chromaprint.h>
#include <QHash>
#include <QSet>
#include <algorithm>
#include <climits>
#include <cmath>
#include <memory>

namespace EpisodeAudio {
Words fingerprint(const QByteArray &pcm) {
    using Context = std::unique_ptr<ChromaprintContext, decltype(&chromaprint_free)>;
    Context ctx(chromaprint_new(CHROMAPRINT_ALGORITHM_TEST2), chromaprint_free);
    uint32_t *raw = nullptr;
    int size = 0;
    if (!ctx || pcm.isEmpty() || pcm.size() % 2 || !chromaprint_start(ctx.get(), 11025, 1) ||
        !chromaprint_feed(ctx.get(), reinterpret_cast<const int16_t *>(pcm.constData()), int(pcm.size()/2)) ||
        !chromaprint_finish(ctx.get()) || !chromaprint_get_raw_fingerprint(ctx.get(), &raw, &size)) return {};
    Words words(raw, raw + size);
    chromaprint_dealloc(raw);
    return words;
}

bool sameRecording(const Words &a, const Words &b) {
    if (qMin(a.size(), b.size()) <= 180) return false;
    for (int offset = -96; offset <= 96; ++offset) {
        const int lo = qMax(0, offset), hi = qMin(a.size(), b.size() + offset);
        if (hi - lo < .85 * qMax(a.size(), b.size())) continue;
        int misses = (hi - lo + 7) / 8 / 10;
        for (int i = lo; i < hi && misses >= 0; i += 8)
            if (qPopulationCount(a[i] ^ b[i-offset]) > 8) --misses;
        if (misses >= 0) return true;
    }
    return false;
}

static QList<int> offsets(const Words &a, const Words &b, int limit) {
    QHash<unsigned, QList<int>> index;
    for (int j = 0; j < b.size(); ++j)
        for (auto key : {b[j] & 65535u, (b[j] >> 16) | 65536u}) {
            auto &positions = index[key];
            if (positions.size() < 40) positions.append(j);
        }
    QHash<int,int> votes;
    for (int i = 0; i < a.size(); i += 3)
        for (auto key : {a[i] & 65535u, (a[i] >> 16) | 65536u}) {
            auto it = index.constFind(key);
            if (it != index.cend() && it->size() < 40)
                for (int j : *it) ++votes[i-j];
        }
    auto keys = votes.keys();
    std::partial_sort(keys.begin(), keys.begin() + qMin<int>(limit, keys.size()), keys.end(),
        [&](int i, int j) { return votes.value(i) == votes.value(j) ? i < j : votes.value(i) > votes.value(j); });
    return keys.mid(0, limit);
}

QList<Match> matches(const Words &a, const Words &b, bool ending, double aEnd, double bEnd) {
    QList<Match> found;
    if (qMin(a.size(), b.size()) <= 180) return {};
    for (int offset : offsets(a,b,12)) {
        const int lo = qMax(0, offset), hi = qMin(a.size(), b.size() + offset);
        if (hi - lo <= 180) continue;
        auto distance = [&](int i) { return int(qPopulationCount(a[i] ^ b[i-offset])); };
        int first = -1, last = -1, streak = 0, lastClose = -1;
        // Anchor both edges with eight consecutive matching words.
        auto finish = [&](bool terminal) {
            if (first < 0 || (ending && first <= lo + 8) || (terminal && last < hi - 9)) return;
            int n = last - first + 1;
            if (n * step < 20 || n * step > (ending ? 300 : 180)) return;
            const double tail = aEnd - bEnd - offset*step;
            const bool extraFootage = terminal && qAbs(tail) > 3;
            if (extraFootage) {
                // One cut can append a logo or scene after the shared credits.
                // Require the match to reach the shorter file's final word.
                if (qAbs(tail) > 10 || n*step < 60 || last != hi-1) return;
            } else if (terminal) {
                // Allow a shorter fade on long credits, measuring both tails
                // from the last stable match rather than the overlap boundary.
                const auto longer = qMax(a.size(), b.size() + offset);
                if (longer - hi > 8 && (n * step < 40 || (longer - last - 1) * step > 3)) return;
            }
            int sum = 0, close = 0;
            for (int j = first; j <= last; ++j) {
                const int d = distance(j);
                sum += d;
                close += d <= 4;
            }
            if (sum >= 6 * n) return;
            const auto distinct = QSet<quint32>(a.begin()+first, a.begin()+last+1).size();
            if (distinct <= 50) return;
            if (extraFootage && (distinct < 150 || sum > 3*n || close < .90*n)) return;
            const bool strong = n * step >= 28 && distinct >= 150 && sum <= 2*n && close >= .98*n &&
                                qMin(a.size(), b.size()) - n >= int(15 / step);
            const double end = extraFootage ? qMin(aEnd, bEnd + offset*step) : aEnd;
            Span span{first * step + midpoint, terminal ? end : (last + 1) * step + midpoint};
            // The 15-minute scan of a short episode can include its outro.
            if (!ending && aEnd > 0 && span.first >= aEnd / 2) return;
            const Match candidate{span, strong, extraFootage && tail > 0};
            for (auto &m : found) {
                if (!agrees(m.span, span)) continue;
                if (strong && !m.strong) m = candidate;
                return;
            }
            found.append(candidate);
        };
        for (int i = lo; i < hi; ++i) {
            if (distance(i) <= 8) {
                lastClose = i;
                if (++streak >= 8) {
                    if (first < 0) first = i - 7;
                    last = i;
                }
            } else {
                streak = 0;
                if (first >= 0 && i - lastClose > 8) {
                    finish(false);
                    first = -1;
                }
            }
        }
        if (ending &&
            qAbs(aEnd - (a.size()*step + 2*midpoint)) <= 3 &&
            qAbs(bEnd - (b.size()*step + 2*midpoint)) <= 3) finish(true);
    }
    QList<Match> result;
    for (const auto &m : std::as_const(found)) {
        if (std::none_of(found.cbegin(),found.cend(),[&](const Match &other) {
            return length(other.span) > length(m.span)+3 && other.span.first <= m.span.first+3 &&
                   other.span.second >= m.span.second-3;
        })) result.append(m);
    }
    return result;
}

// Recovery is for previously confirmed recordings only. A central fragment
// cannot establish either edge, and repeated occurrences are ambiguous.
Span confirmed(const Words &a, const Words &b, Span known, bool ending) {
    const int minimum = ending ? 40 : 28;
    if (known.first < 0 || length(known) < minimum || length(known) > 300 ||
        known.second > b.size()*step + 2*midpoint + 3) return {};
    const int first = qMax(0, qRound((known.first-midpoint)/step));
    const int last = qMin<int>(b.size(), qRound((known.second-midpoint)/step));
    const int n = last-first;
    if (n < int((minimum-2)/step) || QSet<quint32>(b.begin()+first,b.begin()+last).size() < 150) return {};
    int best = 0, low = 0, high = 0, score = INT_MAX;
    for (int offset : offsets(a,b,24)) {
        if (first + offset < 0 || last + offset > a.size()) continue;
        int close = 0, near = 0;
        QList<int> sums{0};
        for (int j = first; j < last; ++j) {
            const int d = qPopulationCount(a[j+offset] ^ b[j]);
            sums.append(sums.last()+d);
            close += d <= 10;
            near += d <= 12;
        }
        if (sums.last() > n*7.5 || close < .90*n || near < .95*n) continue;
        const int edge = int(5/step), block = int(8/step);
        auto good = [&](int l, int r) { return sums[r]-sums[l] <= (r-l)*9.5; };
        if (!good(0,edge) || !good(n-edge,n)) continue;
        bool full = true;
        for (int j = 0; j < n; j += block) full &= good(j,qMin(j+block,n));
        if (!full) continue;
        if (score == INT_MAX) low = high = offset;
        low = qMin(low,offset);
        high = qMax(high,offset);
        if (sums.last() < score) { score = sums.last(); best = offset; }
    }
    if (score == INT_MAX || qMax(high-best,best-low)*step > 3) return {};
    return shifted(known,best*step);
}

double visualCorrection(const QByteArray &a, const QByteArray &b, bool start) {
    constexpr int pixels = 24*16, count = 48;
    if (a.size() != count*pixels || b.size() != a.size()) return 0;
    auto distance = [&](int i, int j) {
        const auto *x = reinterpret_cast<const uchar *>(a.constData()) + (start ? i : count-1-i)*pixels;
        const auto *y = reinterpret_cast<const uchar *>(b.constData()) + (start ? j : count-1-j)*pixels;
        int diff = 0;
        for (int k = 0; k < pixels; ++k) diff += qAbs(int(x[k])-int(y[k]));
        return double(diff)/pixels;
    };
    // Require a unique alignment in moving footage before looking for the cut.
    double errors[15]{};
    for (int shift = -7; shift <= 7; ++shift)
        for (int i = 30; i < 40; ++i) errors[shift+7] += distance(i,i+shift)/10;
    const int best = int(std::min_element(errors,errors+15)-errors)-7;
    if (errors[best+7] > 8) return 0;
    for (int i = -7; i <= 7; ++i)
        if (qAbs(i-best) > 1 && errors[i+7] <= errors[best+7]+2) return 0;
    double diff[40]{};
    for (int i = qMax(0,-best); i < 40; ++i) diff[i] = distance(i,i+best);
    int cut = -1;
    for (int i = qMax(8,3-best); i <= 36; ++i) {
        if (*std::min_element(diff+i-3,diff+i) < 20 || *std::max_element(diff+i,diff+i+3) > 10) continue;
        if (std::count_if(diff+i,diff+40,[](double e){ return e <= 12; })*5 < (40-i)*4) continue;
        if (cut >= 0) return 0;
        cut = i;
    }
    return cut < 0 ? 0 : (start ? cut : count-cut)/8. - 3;
}
}
