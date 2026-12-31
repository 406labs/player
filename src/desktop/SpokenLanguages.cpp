#include "SpokenLanguages.h"
#include <QMap>
#include <algorithm>
#include <cmath>
#include <limits>

namespace SpokenLanguages {
namespace {
constexpr int samplesPerMs = 16, frame = 50, pause = 1000, window = 28000;
// Another language gets a closer look from here on.
constexpr float hint = .05f;
// One that's known gets it from here on, because a window can have just one line of it.
constexpr float trace = .001f;
constexpr int looks = 8;
// How sure a piece has to be, for a language nobody has heard yet and for one that's known. Speech has at least
// one piece that's surer than any shout.
constexpr float certain = .8f, clear = .7f, sure = .9f;
// And for how long, when nobody has heard it yet.
constexpr int proof = 2 * careful.shortest;
// What a change costs. One very sure piece can pay for a change and the change back.
constexpr float change = 1.4f, least = .01f, lean = .1f;
// A shout can sound like any language, and it's no longer than one piece. So a language needs this much
// clear speech, with gaps up to that long. Screams and music can be longer, but most of it is unclear.
constexpr int enough = 4000, gap = 15000, against = 4;
static_assert(enough > fine.longest);

float chance(const Chances &heard, int language) { return size_t(language) < heard.size() ? heard[size_t(language)] : 0; }

// Without speech, a model still names its favorite language. That one needs more to count.
bool heardIn(const Piece &piece, int language, float limit, const Chances &silence) {
    return chance(piece.heard, language) >= 1 - (1 - limit) * (1 - chance(silence, language));
}

// The likeliest language besides the main one.
float strongest(const Piece &window, int main) {
    float result = 0;
    for (int i = 0; i < int(window.heard.size()); ++i) if (i != main) result = std::max(result, chance(window.heard, i));
    return result;
}

// What speaks for the language of a part: how much of it is clear, less a little for the unclear rest, and whether
// a piece is very sure.
struct Proof { int length = 0; bool sure = false; };

// Counts what's in the part and in others around it.
bool spoken(const Parts &parts, const QList<Proof> &proofs, qsizetype at) {
    auto all = proofs[at];
    for (const int step : {-1, 1}) {
        auto last = parts[at];
        for (auto i = at + step; i >= 0 && i < parts.size(); i += step) {
            if (parts[i].language != last.language) continue;
            // A song or a scene right after a shout says nothing about it. Only short turns belong together.
            if (std::max({last.start - parts[i].end, parts[i].start - last.end, parts[i].end - parts[i].start}) > gap) break;
            last = parts[i];
            all.length += proofs[i].length;
            all.sure |= proofs[i].sure;
        }
    }
    return all.length >= enough && all.sure;
}

// How loud each frame is, in decibels.
std::vector<double> levels(const std::vector<float> &audio) {
    constexpr size_t length = frame * samplesPerMs;
    std::vector<double> result;
    for (size_t at = 0; at + length <= audio.size(); at += length) {
        double sum = 0;
        for (size_t i = at; i < at + length; ++i) sum += double(audio[i]) * audio[i];
        result.push_back(10 * std::log10(sum / length * 32768 * 32768 + 1));
    }
    return result;
}

std::vector<double> sums(const std::vector<double> &values) {
    std::vector<double> result{0};
    for (const auto value : values) result.push_back(result.back() + value);
    return result;
}
}

Pieces cut(const std::vector<float> &audio, Size size) {
    const int length = int(audio.size() / samplesPerMs);
    const auto level = levels(audio);
    const int n = int(level.size()), low = size.shortest / frame, high = size.longest / frame;
    if (n < 2 * low) return {{0, length}};
    const auto sum = sums(level);
    const auto mean = [&](int from, int to) {
        from = std::max(0, from);
        to = std::min(n, to);
        return (sum[size_t(to)] - sum[size_t(from)]) / (to - from);
    };
    // How much louder a moment is than the ten seconds around it, plus a price for cutting at all.
    const auto cost = [&](int i) { return i == n ? 0 : mean(i - 2, i + 3) - mean(i - 100, i + 100) + 8; };
    std::vector<double> best(size_t(n) + 1, std::numeric_limits<double>::infinity());
    std::vector<int> before(size_t(n) + 1, 0);
    best[0] = 0;
    for (int i = low; i <= n; ++i) {
        for (int j = std::max(0, i - high); j <= i - low; ++j)
            if (best[size_t(j)] < best[size_t(i)]) {
                best[size_t(i)] = best[size_t(j)];
                before[size_t(i)] = j;
            }
        best[size_t(i)] += cost(i);
    }
    Pieces result;
    for (int i = n; i > 0; i = before[size_t(i)]) result.prepend({before[size_t(i)] * frame, i * frame});
    result.last().end = length;
    return result;
}

QList<int> doubtful(const Pieces &windows, int main) {
    QMap<int, float> doubt;
    for (int i = 0; i < windows.size(); ++i) {
        const float rival = strongest(windows[i], main);
        // Speech leaves hardly a chance for a third language. Music and noise do.
        if (rival >= hint) doubt[i] = rival / (1.01f - rival - chance(windows[i].heard, main));
    }
    auto result = doubt.keys();
    std::stable_sort(result.begin(), result.end(), [&](int a, int b) { return doubt[a] > doubt[b]; });
    return result.mid(0, looks);
}

QList<int> accepted(const Pieces &pieces, int main, const Chances &silence) {
    QList<int> result;
    int spoken = -1, since = 0;
    for (const auto &piece : pieces) {
        const int loudest = piece.heard.empty() ? -1 : int(std::max_element(piece.heard.cbegin(), piece.heard.cend()) - piece.heard.cbegin());
        const int language = loudest >= 0 && heardIn(piece, loudest, certain, silence) ? loudest : -1;
        if (language != spoken) since = piece.start;
        else if (language >= 0 && language != main && piece.end - since >= proof && !result.contains(language)) result << language;
        spoken = language;
    }
    return result;
}

bool possible(const Piece &piece, const Pieces &windows, int main, const QList<int> &languages) {
    bool sure = false;
    for (const auto &window : windows) {
        if (window.end <= piece.start || window.start >= piece.end) continue;
        if (window.heard.empty() || strongest(window, main) >= hint ||
            std::any_of(languages.cbegin(), languages.cend(), [&](int language) { return chance(window.heard, language) >= trace; })) return true;
        sure = true;
    }
    return !sure;
}

Parts follow(const Pieces &pieces, const QList<int> &languages, const Chances &silence) {
    // The likeliest sequence of languages. Every change has a price, and a piece that isn't clear
    // goes with its neighbors, or else with the main language.
    const auto count = size_t(languages.size());
    std::vector<float> best(count);
    std::vector<std::vector<size_t>> before;
    const auto leader = [&] { return size_t(std::max_element(best.cbegin(), best.cend()) - best.cbegin()); };
    for (const auto &piece : pieces) {
        const auto top = leader();
        const float other = best[top] - change;
        const auto likely = [&](size_t i) { return piece.heard.empty() ? float(i == 0) : chance(piece.heard, languages[qsizetype(i)]); };
        // The main language is what silence belongs to anyway.
        bool known = likely(0) >= clear;
        for (size_t i = 1; i < count; ++i) known |= heardIn(piece, languages[qsizetype(i)], clear, silence);
        std::vector<size_t> from(count);
        for (size_t i = 0; i < count; ++i) {
            from[i] = best[i] >= other ? i : top;
            best[i] = std::max(best[i], other) + (known ? std::log(std::max(likely(i), least)) : i ? -lean : 0);
        }
        before.push_back(std::move(from));
    }
    std::vector<size_t> path(before.size());
    auto at = leader();
    for (size_t i = path.size(); i-- > 0;) {
        path[i] = at;
        at = before[i][at];
    }
    const auto merge = [](Parts &parts, const Part &part) {
        if (!parts.isEmpty() && parts.last().language == part.language) parts.last().end = part.end;
        else parts << part;
    };
    Parts found, result;
    QList<Proof> proofs;
    for (size_t i = 0; i < path.size(); ++i) {
        const auto &piece = pieces[qsizetype(i)];
        const int language = languages[qsizetype(path[i])], length = piece.end - piece.start;
        merge(found, {piece.start, piece.end, language});
        proofs.resize(found.size());
        proofs.last().length += heardIn(piece, language, clear, silence) ? length : -length / against;
        proofs.last().sure |= heardIn(piece, language, sure, silence);
    }
    for (qsizetype i = 0; i < found.size(); ++i)
        merge(result, {found[i].start, found[i].end, spoken(found, proofs, i) ? found[i].language : languages.first()});
    return result;
}

Segments clip(const Segments &lines, int start, int end) {
    Segments result;
    for (const auto &line : lines) {
        const auto within = [&](int time) { return time >= start && time < end; };
        QByteArray all;
        bool timed = !line.tokens.isEmpty();
        for (const auto &token : line.tokens) {
            all += token.bytes;
            timed = timed && token.time >= 0;
        }
        auto kept = line;
        if (timed && all == line.text.toUtf8()) {
            // A word can have several tokens, and a character too. Its first one says when it was said.
            kept.tokens.clear();
            QByteArray text;
            const bool spaced = line.text.trimmed().contains(' ');
            bool inside = within(line.tokens.first().time);
            for (const auto &token : line.tokens) {
                const auto first = token.bytes.isEmpty() ? '\0' : token.bytes.front();
                if (spaced ? first == ' ' : (quint8(first) & 0xc0) != 0x80) inside = within(token.time);
                if (!inside) continue;
                kept.tokens << token;
                text += token.bytes;
            }
            if (kept.tokens.isEmpty()) continue;
            if (kept.tokens.size() < line.tokens.size()) {
                kept.text = QString::fromUtf8(text);
                // The times of words aren't exact, and lines must not overlap.
                if (kept.tokens.first().time != line.tokens.first().time) kept.start = std::max(line.start, kept.tokens.first().time);
                if (kept.tokens.last().time != line.tokens.last().time) kept.end = std::min(line.end, kept.tokens.last().time + 300);
            }
        } else if (!within((line.start + line.end) / 2)) continue;
        kept.start = std::max(kept.start, start);
        kept.end = std::min(kept.end, end);
        if (kept.start < kept.end) result << kept;
    }
    return result;
}

QList<Parts> batches(const Parts &parts, int language) {
    QList<Parts> result;
    int length = 0;
    for (const auto &part : parts) {
        if (part.language != language) continue;
        const int more = part.end - part.start + pause;
        if (result.isEmpty() || length + more > window) {
            result.append(Parts{});
            length = 0;
        }
        result.last() << part;
        length += more;
    }
    return result;
}

std::vector<float> join(const std::vector<float> &audio, const Parts &batch) {
    std::vector<float> result;
    for (const auto &part : batch) {
        const auto from = std::min(size_t(part.start) * samplesPerMs, audio.size()), to = std::min(size_t(part.end) * samplesPerMs, audio.size());
        if (!result.empty()) result.resize(result.size() + pause * samplesPerMs);
        result.insert(result.end(), audio.cbegin() + std::ptrdiff_t(from), audio.cbegin() + std::ptrdiff_t(to));
    }
    return result;
}

Segments restore(const Segments &lines, const Parts &batch) {
    Segments result;
    int at = 0;
    for (const auto &part : batch) {
        const int length = part.end - part.start;
        // The end of a word can seem to be in the pause.
        for (auto line : clip(lines, at, at + length + pause)) {
            const auto place = [&](int time) { return part.start + std::clamp(time - at, 0, length); };
            line.start = place(line.start);
            line.end = place(line.end);
            for (auto &token : line.tokens) token.time = token.time < 0 ? token.time : place(token.time);
            // Without a single letter, nobody said anything.
            const bool said = std::any_of(line.text.cbegin(), line.text.cend(), [](QChar c) { return c.isLetterOrNumber(); });
            if (said && line.start < line.end) result << line;
        }
        at += length + pause;
    }
    return result;
}
}
