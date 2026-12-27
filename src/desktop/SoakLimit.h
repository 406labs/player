#pragma once

#include <climits>

// Tells a short spike in Player's open handles from a leak. The first reading over the limit doesn't
// decide it: the soak goes on until the count is back under the limit or has had enough readings.
class SoakLimit {
public:
    static constexpr int allowed = 128, patience = 5;
    enum Verdict { Under, Over, Back, Leak };

    Verdict add(int count) {
        if (++readings == 4) baseline = count;
        if (baseline < 0) return Under;
        if (count <= limit()) {
            const bool spike = over > 0;
            over = 0;
            return spike ? Back : Under;
        }
        return ++over > patience ? Leak : Over;
    }
    // The soak mustn't end before it knows.
    bool undecided() const { return over > 0; }
    bool measured() const { return readings == 4; }
    int limit() const { return baseline + allowed; }

    // Whether a count has grown in each of the last eight cycles. A library that leaks now and then doesn't do that.
    bool growsSteadily(int count) {
        rises = count > last ? rises + 1 : 0;
        last = count;
        return rises >= 8;
    }
private:
    int readings = 0, baseline = -1, over = 0, last = INT_MAX, rises = 0;
};
