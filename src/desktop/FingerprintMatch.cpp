#include "FingerprintMatch.h"
#include <chromaprint.h>
#include <QHash>
#include <QSet>
#include <algorithm>
#include <climits>
#include <cmath>
#include <memory>

namespace EpisodeAudio {
struct Fingerprinter::Context {
    std::unique_ptr<ChromaprintContext, decltype(&chromaprint_free)> chroma{chromaprint_new(CHROMAPRINT_ALGORITHM_TEST2), chromaprint_free};
    bool ok = chroma && chromaprint_start(chroma.get(), 11025, 1);
};
Fingerprinter::Fingerprinter() : context(std::make_unique<Context>()) {}
Fingerprinter::~Fingerprinter() = default;

void Fingerprinter::feed(const QByteArray &pcm) {
    context->ok = context->ok && pcm.size() % 2 == 0 &&
        chromaprint_feed(context->chroma.get(), reinterpret_cast<const int16_t *>(pcm.constData()), int(pcm.size()/2));
}

Words Fingerprinter::finish() {
    uint32_t *raw = nullptr;
    int size = 0;
    if (!context->ok || !chromaprint_finish(context->chroma.get()) ||
        !chromaprint_get_raw_fingerprint(context->chroma.get(), &raw, &size)) return {};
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

// Whether a stretch of 10 seconds or more could match at this alignment. Almost none can, so this
// is most of the work. Every such stretch fills at least one whole block. The loop has no branches
// and counts bits by hand, so compilers turn it into vector code on every processor.
static bool promising(const quint32 *a, const quint32 *b, int size) {
    constexpr int block = 32, few = 8;
    for (int i = 0; i + block <= size; i += block) {
        quint32 close = 0;
        for (int k = i; k < i + block; ++k) {
            quint32 x = a[k] ^ b[k];
            x -= (x >> 1) & 0x55555555u;
            x = (x & 0x33333333u) + ((x >> 2) & 0x33333333u);
            x = (x + (x >> 4)) & 0x0f0f0f0fu;
            x += x >> 8;
            x += x >> 16;
            close += (x & 63u) <= 8;
        }
        if (close >= few) return true;
    }
    return false;
}

// Whether both hold the same recording from first to last. Files rarely start within the same step, so a word
// of one lies between two words of the other, and the same sound differs by 0.6 to 2.6 bits on average, by
// chance. So only the bits that fit neither of those two words count. In 3,463 pairs of real files, a clean
// copy has at most 1.03 of those, a replayed scene at least 1.55, and different sound at least 4.7.
static bool nearPerfect(const Words &a, const Words &b, int first, int last, int offset) {
    const int n = last-first+1;
    const auto at = [](const Words &words, int i) { return words[qBound(0,i,int(words.size())-1)]; };
    for (int side : {-1,1}) {
        // Each file is held against the other, so it doesn't matter which one is open.
        int aSum = 0, bSum = 0, aClose = 0, bClose = 0;
        for (int i = first; i <= last; ++i) {
            const auto x = a[i], y = b[i-offset];
            const int aBits = qPopulationCount((x ^ y) & (x ^ at(b,i-offset+side)));
            const int bBits = qPopulationCount((x ^ y) & (y ^ at(a,i-side)));
            aSum += aBits;
            bSum += bBits;
            aClose += aBits <= 4;
            bClose += bBits <= 4;
        }
        if (qMax(aSum,bSum) <= 1.25*n && qMin(aClose,bClose) >= .98*n) return true;
    }
    return false;
}

QList<Shared> shared(const Part &pa, double aDuration, const Part &pb, double bDuration, double minimum, bool bIsTemplate) {
    constexpr double longest = 300;
    constexpr int fewest = 180;
    const auto &a = pa.words, &b = pb.words;
    struct Run { Shared shared; int a, b, size; double weight; };
    QList<Run> runs;
    if (qMin(a.size(), b.size()) <= fewest) return {};
    for (int offset = fewest-int(b.size()); offset <= a.size()-fewest; ++offset) {
        const int lo = qMax(0, offset), hi = int(qMin(a.size(), b.size() + offset));
        if (!promising(a.constData()+lo, b.constData()+lo-offset, hi-lo)) continue;
        auto distance = [&](int i) { return int(qPopulationCount(a[i] ^ b[i-offset])); };
        int first = -1, last = -1, streak = 0, lastClose = -1;
        // Anchor both edges with eight consecutive matching words.
        auto finish = [&] {
            if (first < 0) return;
            const int n = last - first + 1;
            const double seconds = n * step;
            if (seconds < minimum || seconds > longest) return;
            // What touches the edge of a cut part may go on outside it.
            const bool aCut = (pa.offset > 0 && first <= 8) || (!pa.last && last >= a.size()-9);
            const bool bCut = (pb.offset > 0 && first-offset <= 8) || (!pb.last && last-offset >= b.size()-9);
            if (aCut || (bCut && !bIsTemplate)) return;
            int sum = 0, close = 0;
            for (int j = first; j <= last; ++j) {
                const int d = distance(j);
                sum += d;
                close += d <= 4;
            }
            if (sum >= 6 * n) return;
            const auto distinct = QSet<quint32>(a.begin()+first, a.begin()+last+1).size();
            if (distinct <= qMin(50., n*.5)) return;
            Shared s{{pa.time(first), pa.time(last+1)}, {pb.time(first-offset), pb.time(last+1-offset)}, double(sum)/n,
                     seconds >= 28 && distinct >= 150 && qMin(a.size(), b.size()) - n >= int(15 / step) &&
                         nearPerfect(a, b, first, last, offset)};
            // Fingerprints stop a little before the sound does, and credits often fade out. When both files end
            // with the match, so does the segment. When one goes on, with a logo for example, it ends where the
            // other file does, but only a long and close match can show that.
            const double aLeft = aDuration - s.a.second, bLeft = bDuration - s.b.second;
            const double fade = midpoint + (seconds >= 40 ? 3 : 1);
            if (last >= hi-9 && qMax(aLeft,bLeft) <= fade) {
                s.a.second = aDuration;
                s.b.second = bDuration;
            } else if (const double left = qMin(aLeft,bLeft); last == hi-1 && left > 0 && left <= fade && seconds >= 60 &&
                       distinct >= 150 && sum <= 3*n && close >= .90*n) {
                s.a.second += left;
                s.b.second += left;
            }
            runs.append({s, first, first-offset, n, n*(8-s.bits)});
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
                    finish();
                    first = -1;
                }
            }
        }
        finish();
    }
    // Neighboring alignments find the same thing again, only worse.
    std::sort(runs.begin(), runs.end(), [](const Run &x, const Run &y) { return x.weight > y.weight; });
    const auto common = [](int x, int xSize, int y, int ySize) { return qMin(x+xSize, y+ySize) - qMax(x, y); };
    QList<Run> kept;
    for (const auto &r : std::as_const(runs))
        if (std::none_of(kept.cbegin(), kept.cend(), [&](const Run &k) {
            return common(r.a,r.size,k.a,k.size) > r.size/2 && common(r.b,r.size,k.b,k.size) > r.size/2;
        })) kept.append(r);
    QList<Shared> result;
    for (const auto &k : std::as_const(kept)) result.append(k.shared);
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

std::optional<double> pictureCut(const QList<Change> &changes, Span within, bool start) {
    constexpr int around = 3;
    std::optional<double> found;
    for (int i = around; i+around < changes.size(); ++i) {
        const auto &change = changes[i];
        if (change.time < within.first || change.time > within.second || change.amount < 20) continue;
        // It has to stand out from the motion before and after it.
        QList<double> near;
        for (int k = -around; k <= around; ++k) if (k) near.append(changes[i+k].amount);
        std::sort(near.begin(),near.end());
        if (change.amount < 2*(near[around]+1)) continue;
        found = change.time;
        if (!start) break;
    }
    return found;
}
}
