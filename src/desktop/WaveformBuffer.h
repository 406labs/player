#pragma once
#include <QList>
#include <algorithm>
#include <cmath>
#include <optional>

// Peaks of one continuous stretch of an audio track. It grows at either end, so
// nothing already read has to be read again.
struct WaveformBuffer {
    static constexpr double step = .01;
    // Room for the longest view and its margins.
    static constexpr double longest = 450;

    struct Piece {
        double start, length;
        bool before; // Joins the front of the buffer instead of its end.
        double end() const { return start + length; }
    };

    double start = 0; // Always a whole second.
    QList<double> bins; // The absolute peak of each step.
    QList<double> onsets; // Times where a sound starts.

    double end() const { return start + bins.size() * step; }
    bool covers(double from, double to) const { return from > start - step / 2 && to < end() + step / 2; }
    bool touches(double from, double to) const { return to > start && from < end() + step / 2; }

    // What to read next for a view: the view itself, then what follows it, then what
    // precedes it, each as far as the view is wide. Without a buffer, a new one starts at the view.
    static std::optional<Piece> next(const WaveformBuffer *buffer, double from, double to) {
        const double span = to - from, last = std::ceil(to + span + 15);
        if (!buffer) return Piece{std::floor(from), last - std::floor(from), false};
        const auto after = Piece{buffer->end(), last - buffer->end(), false};
        if (to >= buffer->end() + step / 2) return after;
        double first = from;
        if (from > buffer->start - step / 2) {
            if (to + span > buffer->end()) return after;
            first = std::max(0., from - span);
            if (first > buffer->start - step / 2) return {};
            first = std::floor(first / 15) * 15;
        }
        return Piece{std::floor(first), buffer->start - std::floor(first), true};
    }

    void append(const QList<double> &values) {
        bins += values;
        const auto extra = bins.size() - qsizetype(longest / step);
        if (extra > 0) {
            const auto drop = (extra + 99) / 100;
            bins.remove(0, drop * 100);
            start += drop;
        }
        findOnsets();
    }
    void prepend(const QList<double> &values) {
        start = std::round(start - values.size() * step);
        bins = values + bins;
        if (bins.size() > qsizetype(longest / step)) bins.resize(qsizetype(longest / step));
        findOnsets();
    }

private:
    void findOnsets() {
        onsets.clear();
        const double peak = bins.isEmpty() ? 0 : *std::max_element(bins.cbegin(), bins.cend());
        int quiet = 5;
        for (qsizetype i = 0; i < bins.size(); ++i) {
            if (bins.at(i) < std::max(.025, peak * .18)) ++quiet;
            else {
                if (quiet >= 5) onsets.append(start + step * i);
                quiet = 0;
            }
        }
    }
};
