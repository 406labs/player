#include "DriftDetect.h"
#include <QtEndian>
#include <algorithm>
#include <cmath>

namespace DriftDetect {
void Energy::feed(const QByteArray &pcm) {
    rest += pcm;
    constexpr int bytes = frameSamples * 2;
    qsizetype used = 0;
    for (; used + bytes <= rest.size(); used += bytes) {
        double power = 0;
        for (int i = 0; i < bytes; i += 2) {
            const double sample = qFromLittleEndian<qint16>(rest.constData() + used + i) / 32768.;
            power += sample * sample;
        }
        frames.append(float(10 * std::log10(power / frameSamples + 1e-10)));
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

Result detect(const QList<float> &speech, const QList<Cue> &cues, std::optional<Pin> pin) {
    Result result;
    // A few minutes of lines and audio are needed for a reliable answer.
    if (cues.size() < 40 || speech.size() < int(120 / frameSeconds)) return result;
    const Scorer scorer(speech, cues);
    Fit found;
    double runnerUp = -INFINITY;
    if (pin) {
        const auto through = [&](double rate) { return pin->videoTime - pin->cueStart * rate - pin->shift; };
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
    // Each half of the lines, fitted on its own, must agree on the middle.
    // A cut that differs from the subtitles' release breaks this.
    const auto half = cues.size() / 2;
    const auto first = scorer.best(found.rate - .01, found.rate + .01, .0005, found.offset - 5, found.offset + 5, .05, 0, half);
    const auto second = scorer.best(found.rate - .01, found.rate + .01, .0005, found.offset - 5, found.offset + 5, .05, half);
    const double middle = cues.at(half).start;
    result.disagreement = std::abs(middle * first.rate + first.offset - middle * second.rate - second.offset);
    if (found.score <= 0 || found.score < 1.5 * std::max(0., runnerUp)) result.outcome = Outcome::Unclear;
    else if (result.disagreement > 1.5) result.outcome = Outcome::Inconsistent;
    else result.outcome = Outcome::Found;
    return result;
}
}
