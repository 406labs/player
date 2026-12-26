#include "DriftDetect.h"
#include <QtEndian>
#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace DriftDetect {
void Energy::feed(const QByteArray &pcm) {
    rest += pcm;
    constexpr int bytes = frameSamples * 4;
    qsizetype used = 0;
    for (; used + bytes <= rest.size(); used += bytes) {
        double power[2]{};
        for (int i = 0; i < bytes; i += 2) {
            const double sample = qFromLittleEndian<qint16>(rest.constData() + used + i) / 32768.;
            power[i / 2 % 2] += sample * sample;
        }
        frames.append(float(10 * std::log10(std::max(power[0], power[1]) / frameSamples + 1e-10)));
    }
    rest.remove(0, used);
}

QList<float> speech(const QList<float> &decibels) {
    const auto n = decibels.size();
    if (n == 0) return {};
    // The quiet floor of each second, smoothed over 20 seconds, so that a loud
    // scene doesn't count as more speech than a quiet one.
    constexpr int block = 40, reach = 400;
    QList<double> floors;
    for (qsizetype i = 0; i < n; i += block) {
        std::vector<float> part(decibels.cbegin() + i, decibels.cbegin() + std::min(n, i + block));
        const auto quiet = part.begin() + qsizetype(part.size() * .2);
        std::nth_element(part.begin(), quiet, part.end());
        floors.append(*quiet);
    }
    QList<double> prefix{0};
    prefix.reserve(n + 1);
    for (qsizetype i = 0; i < n; ++i) prefix.append(prefix.last() + floors.at(i / block));
    QList<float> result(n);
    double total = 0;
    for (qsizetype i = 0; i < n; ++i) {
        // Pad the edges with the first and last floors.
        const auto lo = i - reach, hi = i + reach + 1;
        double sum = prefix.at(std::min(hi, n)) - prefix.at(std::max<qsizetype>(lo, 0));
        if (lo < 0) sum += -lo * floors.first();
        if (hi > n) sum += (hi - n) * floors.last();
        const double above = decibels.at(i) - sum / (2 * reach + 1) - 6;
        result[i] = float(std::clamp(above, 0., 15.));
        total += result[i];
    }
    const float mean = float(total / n);
    for (auto &value : result) value -= mean;
    return result;
}

namespace {
struct Fit {
    double rate = 1, offset = 0, score = -INFINITY;
};

class Scorer {
public:
    Scorer(const QList<float> &speech, const QList<Cue> &cues) : cues(cues), frames(speech.size()) {
        prefix.reserve(speech.size() + 1);
        prefix.append(0);
        for (const auto value : speech) prefix.append(prefix.last() + value);
    }
    // Average speech under the lines when placed at this timing.
    double score(double rate, double offset, qsizetype from = 0, qsizetype to = -1) const {
        if (to < 0) to = cues.size();
        double sum = 0, length = 0;
        for (auto i = from; i < to; ++i) {
            const auto &cue = cues.at(i);
            const auto a = frame(cue.start * rate + offset + cue.shift);
            const auto b = frame(cue.end * rate + offset + cue.shift);
            sum += prefix.at(b) - prefix.at(a);
            length += cue.end - cue.start;
        }
        return length > 0 ? sum / length : 0;
    }
    Fit best(double rateFrom, double rateTo, double rateStep, double offsetFrom, double offsetTo, double offsetStep,
             qsizetype from = 0, qsizetype to = -1) const {
        Fit result;
        for (double rate = rateFrom; rate <= rateTo + 1e-9; rate += rateStep)
            for (double offset = offsetFrom; offset <= offsetTo + 1e-9; offset += offsetStep) {
                const double value = score(rate, offset, from, to);
                if (value > result.score) result = {rate, offset, value};
            }
        return result;
    }
private:
    qsizetype frame(double seconds) const {
        return std::clamp<qsizetype>(qsizetype(std::floor(seconds / frameSeconds)), 0, frames);
    }
    const QList<Cue> &cues;
    qsizetype frames;
    QList<double> prefix;
};
}

namespace {
// Normalized rises in speech (or falls, going down), so that a jump costs the
// same in any recording. Returned as a running sum.
QList<double> onsets(const QList<float> &speech, bool down = false) {
    constexpr int reach = 2;
    const auto n = speech.size();
    const int sign = down ? -1 : 1;
    QList<double> rise(n, 0);
    double mean = 0;
    for (qsizetype i = reach; i + reach < n; ++i)
        mean += rise[i] = std::max(0.f, sign * (speech.at(i + reach) - speech.at(i - reach)));
    mean /= std::max<qsizetype>(1, n);
    double variance = 0;
    for (auto &value : rise) {
        value -= mean;
        variance += value * value;
    }
    const double deviation = std::sqrt(variance / std::max<qsizetype>(1, n));
    if (deviation <= 0) return {};
    QList<double> prefix{0};
    prefix.reserve(n + 1);
    for (const auto value : std::as_const(rise)) prefix.append(prefix.last() + value / deviation);
    return prefix;
}

struct Segments {
    double total = -INFINITY;
    QList<int> steps;  // offset index for each line
};
constexpr double jumpReach = 10, jumpStep = .02, jumpPenalty = 150;
constexpr int jumpCount = 2 * int(jumpReach / jumpStep + .5) + 1, centre = jumpCount / 2;

// Choose an offset for each line, paying a penalty for every change, so that
// line starts fall where speech starts. A single noisy line can't buy a jump.
Segments segment(const QList<double> &prefix, const QList<Cue> &cues, double rate, double offset, int pinned) {
    const auto frames = prefix.size() - 1;
    const auto n = cues.size();
    auto sum = [&](double from, double to) {
        const auto a = std::clamp<qsizetype>(qsizetype(std::floor(from / frameSeconds)), 0, frames);
        const auto b = std::clamp<qsizetype>(qsizetype(std::floor(to / frameSeconds)), 0, frames);
        return prefix.at(b) - prefix.at(a);
    };
    std::vector<double> score(jumpCount), next(jumpCount);
    std::vector<int> back(size_t(n) * jumpCount);
    for (qsizetype i = 0; i < n; ++i) {
        const double base = cues.at(i).start * rate + offset + cues.at(i).shift;
        const int best = i ? int(std::max_element(score.begin(), score.end()) - score.begin()) : 0;
        for (int d = 0; d < jumpCount; ++d) {
            const double t = base + (d - centre) * jumpStep;
            // Lines usually appear just before their first word.
            double local = sum(t - .1, t + .3);
            if (i == pinned && d != centre) local = -1e18;
            int from = d;
            double value = 0;
            if (i) {
                value = score[d];
                if (score[best] - jumpPenalty > value) { value = score[best] - jumpPenalty; from = best; }
            }
            next[d] = value + local;
            back[size_t(i) * jumpCount + d] = from;
        }
        std::swap(score, next);
    }
    Segments result;
    int d = int(std::max_element(score.begin(), score.end()) - score.begin());
    result.total = score[d];
    result.steps.resize(n);
    for (auto i = n; i-- > 0;) {
        result.steps[i] = d;
        d = back[size_t(i) * jumpCount + d];
    }
    return result;
}
}

Result detect(const QList<float> &speech, const QList<Cue> &unordered, std::optional<Pin> pin) {
    Result result;
    // A few minutes of lines and audio are needed for a reliable answer.
    if (unordered.size() < 40 || speech.size() < int(120 / frameSeconds)) return result;
    auto cues = unordered;
    std::stable_sort(cues.begin(), cues.end(), [](const Cue &a, const Cue &b) { return a.start < b.start; });
    const Scorer scorer(speech, cues);
    Fit found;
    double runnerUp = -INFINITY;
    const auto through = [&](double rate) { return pin->videoTime - pin->cueStart * rate - pin->shift; };
    if (pin) {
        QList<Fit> fits;
        for (double rate = minRate; rate <= maxRate + 1e-9; rate += .0001)
            fits.append({rate, through(rate), scorer.score(rate, through(rate))});
        found = *std::max_element(fits.cbegin(), fits.cend(), [](const Fit &a, const Fit &b) { return a.score < b.score; });
        for (const auto &fit : std::as_const(fits))
            if (std::abs(fit.rate - found.rate) > .005) runnerUp = std::max(runnerUp, fit.score);
    } else {
        // A coarse search over every plausible timing, then a fine one around the best.
        constexpr double rateStep = .001, offsetStep = .25, reach = 60;
        const int rates = qRound((maxRate - minRate) / rateStep) + 1, offsets = qRound(2 * reach / offsetStep) + 1;
        QList<double> grid(rates * offsets);
        int best = 0;
        for (int i = 0; i < rates; ++i)
            for (int j = 0; j < offsets; ++j) {
                const auto value = grid[i * offsets + j] = scorer.score(minRate + i * rateStep, -reach + j * offsetStep);
                if (value > grid.at(best)) best = i * offsets + j;
            }
        const int row = best / offsets, column = best % offsets;
        // The best timing that differs in both speed and offset.
        for (int i = 0; i < rates; ++i)
            for (int j = 0; j < offsets; ++j)
                if (std::abs(i - row) > 5 && std::abs(j - column) > 20) runnerUp = std::max(runnerUp, grid.at(i * offsets + j));
        const double rate = minRate + row * rateStep, offset = -reach + column * offsetStep;
        found = scorer.best(std::max(minRate, rate - .002), std::min(maxRate, rate + .002), .0001, offset - 1, offset + 1, .02);
    }
    result.rate = found.rate;
    result.offset = found.offset;
    result.score = found.score;
    result.runnerUp = runnerUp;
    if (found.score <= 0 || found.score < 1.5 * std::max(0., runnerUp)) return result;
    result.outcome = Outcome::Found;

    // Refine against speech onsets, choosing the speed together with the jumps
    // so that a slightly wrong speed isn't patched with extra jumps.
    const auto prefix = onsets(speech);
    if (prefix.isEmpty()) return result;
    int pinned = -1;
    if (pin) {
        double nearest = INFINITY;
        for (int i = 0; i < cues.size(); ++i)
            if (std::abs(cues.at(i).start - pin->cueStart) < nearest) { nearest = std::abs(cues.at(i).start - pin->cueStart); pinned = i; }
    }
    const double middle = cues.at(cues.size() / 2).start;
    Segments chosen;
    double chosenRate = found.rate, chosenOffset = found.offset;
    for (int k = -10; k <= 10; ++k) {
        const double rate = found.rate + k * .0001;
        if (rate < minRate || rate > maxRate) continue;
        // Turn the speed around the middle line, or around the pin.
        const double offset = pin ? through(rate) : found.offset - (rate - found.rate) * middle;
        auto candidate = segment(prefix, cues, rate, offset, pinned);
        if (candidate.total > chosen.total) { chosen = std::move(candidate); chosenRate = rate; chosenOffset = offset; }
    }
    result.rate = chosenRate;
    result.offset = chosenOffset + (chosen.steps.first() - centre) * jumpStep;
    for (int i = 1; i < cues.size(); ++i)
        if (chosen.steps.at(i) != chosen.steps.at(i - 1))
            result.jumps.append({cues.at(i).start, (chosen.steps.at(i) - chosen.steps.at(i - 1)) * jumpStep});
    // A pin already fixes the offset.
    if (pin) return result;

    // Move every line together until line ends fall where speech ends. Lines
    // shown ahead of the first word end on time, so they settle earlier.
    const auto falls = onsets(speech, true);
    if (falls.isEmpty()) return result;
    const auto frames = falls.size() - 1;
    auto sum = [&](double from, double to) {
        const auto a = std::clamp<qsizetype>(qsizetype(std::floor(from / frameSeconds)), 0, frames);
        const auto b = std::clamp<qsizetype>(qsizetype(std::floor(to / frameSeconds)), 0, frames);
        return falls.at(b) - falls.at(a);
    };
    double bestEnd = -INFINITY, endShift = 0;
    for (double d = -2; d <= 1 + 1e-9; d += jumpStep) {
        double value = 0;
        for (int i = 0; i < cues.size(); ++i) {
            const auto &cue = cues.at(i);
            const double t = cue.end * chosenRate + chosenOffset + (chosen.steps.at(i) - centre) * jumpStep + cue.shift + d;
            // Lines usually leave just after their last word.
            value += sum(t - .3, t + .1);
        }
        if (value > bestEnd) { bestEnd = value; endShift = d; }
    }
    // More than a second ahead of speech is not a reading lead-in.
    result.leadIn = std::clamp(-endShift, 0., 1.);
    return result;
}

Placement settle(const Result &result, double from) {
    const auto place = [&](double target) { return std::clamp(from, target - result.leadIn, target); };
    Placement placement{place(result.offset), {}};
    double target = result.offset, placed = placement.offset;
    for (const auto &jump : result.jumps) {
        const double next = place(target += jump.delta);
        if (next != placed) placement.jumps.append({jump.cueStart, next - placed});
        placed = next;
    }
    return placement;
}
}
