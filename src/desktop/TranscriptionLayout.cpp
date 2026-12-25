#include "TranscriptionCues.h"
#include <QRegularExpression>
#include <QSet>
#include <QTextBoundaryFinder>
#include <algorithm>
#include <cmath>
#include <limits>

namespace TranscriptionCues {
namespace {
struct Word {
    QString text;
    bool space;
    int width, letters, start, end;
    float probability;
    bool turn = false;

    int weight() const { return std::clamp(85 + letters * 32, 125, 440); }
    bool sentence() const { return endsSentence(text); }
    bool clause() const {
        static const QRegularExpression punctuation("[,:;—、，：；]$");
        return text.contains(punctuation);
    }
};
using Words = QList<Word>;

bool wide(QChar c) {
    const auto script = c.script();
    return script == QChar::Script_Han || script == QChar::Script_Hangul || script == QChar::Script_Hiragana ||
           script == QChar::Script_Katakana || (c.unicode() >= 0x3000 && c.unicode() <= 0x303f);
}

// Whitespace delimits Western words. Use Unicode line breaking inside
// unspaced runs so CJK punctuation remains with the right character.
Words wordsFor(const Segment &line) {
    QByteArray bytes;
    QList<int> tokenEnds;
    for (const auto &token : line.tokens) {
        bytes += token.bytes;
        tokenEnds.append(int(bytes.size()));
    }
    const bool timed = !bytes.isEmpty() && bytes == line.text.toUtf8();
    Words words;
    int offset = 0, token = 0;
    bool space = false;
    auto add = [&](const QString &text, qsizetype at) {
        int letters = 0, width = 0, start = -1, end = -1;
        float sum = 0;
        for (int i = 0; i < text.size();) {
            const auto c = text.at(i);
            const int length = c.isHighSurrogate() ? 2 : 1;
            while (token < tokenEnds.size() && tokenEnds[token] <= offset) ++token;
            if (timed && c.isLetterOrNumber() && token < line.tokens.size()) {
                const auto &t = line.tokens.at(token);
                if (!letters) start = t.time;
                end = t.time;
                ++letters;
                sum += t.probability;
            }
            if (!c.isMark()) width += wide(c) || length == 2 ? 2 : 1;
            if (c.unicode() < 128) ++offset;
            else offset += int(QStringView(text).mid(i, length).toUtf8().size());
            i += length;
        }
        words.append({text, space, width, letters, start, end, letters ? sum / letters : 0,
                      !words.isEmpty() && line.turns.contains(int(at))});
        space = false;
    };
    // A turn needs a word of its own even where no line could break.
    auto append = [&](const QString &text, qsizetype at) {
        qsizetype from = 0;
        for (const int turn : line.turns)
            if (turn > at + from && turn < at + text.size()) {
                add(text.mid(from, turn - at - from), at + from);
                from = turn - at;
            }
        add(text.mid(from), at + from);
    };
    static const QRegularExpression runs(R"(\s+|\S+)", QRegularExpression::UseUnicodePropertiesOption);
    auto it = runs.globalMatch(line.text);
    while (it.hasNext()) {
        const auto match = it.next();
        const auto text = match.captured();
        if (text.first(1).trimmed().isEmpty()) {
            offset += int(text.toUtf8().size());
            space = true;
        } else if (std::any_of(text.cbegin(), text.cend(), wide)) {
            QTextBoundaryFinder finder(QTextBoundaryFinder::Line, text);
            int previous = 0;
            for (int next = int(finder.toNextBoundary()); next > previous; next = int(finder.toNextBoundary())) {
                append(text.mid(previous, next - previous), match.capturedStart() + previous);
                previous = next;
            }
        } else append(text, match.capturedStart());
    }
    return words;
}

bool align(Words &words, const Segment &line) {
    int matched = 0, last = -1;
    QSet<QString> unique;
    for (int i = 0; i < words.size(); ++i) {
        auto &w = words[i];
        unique.insert(w.text);
        if (w.start < 0 || w.start < line.start - 2400 || w.start > line.end + 2800 ||
            w.end < w.start || w.end > line.end + 2800) continue;
        if (w.end - w.start > 1000) w.start = w.end - w.weight();
        if (last < 0) {
            for (int j = i-1; j >= 0; --j)
                words[j].start = words[j].end = std::max(line.start - 300, words[j+1].start - words[j].weight());
        } else {
            if (w.start + 250 < words[last].start) return false;
            for (int j = last+1; j < i; ++j)
                words[j].start = words[j].end = words[last].start + (w.start - words[last].start) * (j-last) / (i-last);
        }
        ++matched;
        last = i;
    }
    if (matched == 0 || matched * 2 < words.size() || (words.size() > 8 && unique.size() <= 4)) return false;
    for (int j = last+1; j < words.size(); ++j) {
        const int step = (line.end + 140 - words[j-1].start) / int(words.size()-j);
        words[j].start = words[j].end = words[j-1].start + std::clamp(step, 60, words[j].weight());
    }
    // A stray low-confidence first token can otherwise leave the entire
    // sentence visible during the pause it was meant to follow.
    if (words.size() > 1) {
        auto &first = words[0];
        const int gap = words[1].start - first.end;
        static const QSet<QString> shortStarts{"what", "the", "and", "i", "is", "in", "we", "it", "your"};
        if (gap > 1500 && !first.sentence() && !first.clause() && (first.probability < .65f ||
            (gap > 2000 && (words.size() == 2 || gap > 3600 || shortStarts.contains(first.text.toLower())))))
            first.start = first.end = words[1].start - first.weight();
    }
    int previous = -35;
    for (auto &word : words) {
        previous = std::max(previous + 35, word.start);
        const int pad = std::clamp(90 + word.letters * 11, 100, 175);
        word.start = std::max(0, previous - pad);
        word.end = std::max(previous, word.end) + 155;
    }
    return true;
}

struct Phrase {
    int start, end, width;
    QString text;
    bool aligned;
};

int width(const Words &words, int first, int end) {
    int size = 0;
    for (int i = first; i < end; ++i)
        size += words[i].width + int(i > first && words[i].space);
    return size;
}

QString wrap(const Words &words, int first, int end, int limit = 42) {
    static const QRegularExpression dash("^[-–—]");
    int split = -1;
    const int size = width(words, first, end);
    if (size > limit) {
        double best = std::numeric_limits<double>::infinity();
        int left = 0;
        for (int i = first + 1; i < end; ++i) {
            const auto &prev = words[i-1];
            left += prev.width + int(i-1 > first && prev.space);
            const int right = size - left - int(words[i].space);
            const double cost = (std::max(0, left - limit) + std::max(0, right - limit)) * 8 +
                                std::abs(left - right) * .25 + (prev.sentence() || prev.clause() ? 0 : 3) +
                                // A row starting with a dash would read as another speaker.
                                (words[i].text.contains(dash) ? 1000 : 0);
            if (cost < best) { best = cost; split = i; }
        }
    }
    QString text;
    for (int i = first; i < end; ++i) {
        if (i == split) text += '\n';
        else if (i > first && words[i].space) text += ' ';
        text += words[i].text;
    }
    return text;
}

// The end of the speaker's part that starts at this word.
int turnEnd(const Words &words, int first, int end) {
    do ++first; while (first < end && !words[first].turn);
    return first;
}

// A cue shared by several speakers gives each one a line led by a dash.
QString dialogue(const Words &words, int first, int end) {
    if (turnEnd(words, first, end) == end) return wrap(words, first, end);
    QStringList parts;
    for (int next; first < end; first = next) {
        next = turnEnd(words, first, end);
        parts << "– " + wrap(words, first, next, 40);
    }
    return parts.join('\n');
}

double breakCost(const Words &words, int next, int gap) {
    const auto &last = words[next-1];
    static const QSet<QString> incomplete{"a", "an", "the", "to", "of", "on", "by", "and", "in", "my", "that",
                                          "at", "your", "for", "with", "its", "he", "she", "but", "or", "are", "is"};
    static const QSet<QString> honorific{"mr.", "ms.", "dr.", "mrs."};
    const auto key = last.text.toLower();
    double cost = 0;
    if (last.sentence()) cost = -3;
    else if (last.clause()) cost = -1.5;
    else if (incomplete.contains(key)) cost = 5;
    if (gap > 350) cost -= 3;
    if (words[next].start - last.start > 420) cost -= 1;
    if (honorific.contains(key)) cost += 8;
    return cost;
}

// Minimize the reading speed and pause penalties over one decoder segment.
// The two-line limit bounds the search even for scripts without spaces.
void split(const Words &words, QList<Phrase> &out) {
    const int n = int(words.size());
    QList<double> best(n + 1, 0);
    QList<int> next(n, n);
    for (int i = n-1; i >= 0; --i) {
        best[i] = std::numeric_limits<double>::infinity();
        int size = 0, firstLine = 0;
        double pauses = 0;
        for (int j = i+1; j <= n; ++j) {
            const auto &last = words[j-1];
            size += last.width + int(j > i+1 && last.space);
            if (size <= 42) firstLine = size + int(j < n && words[j].space);
            const int span = last.end - words[i].start;
            if (j > i+1 && (span > 7200 || size - firstLine > 42)) break;
            if (j > i+1) pauses += std::max(0, last.start - words[j-2].end - 550) * .026;
            const int available = j < n ? words[j].start - words[i].start : span + 550;
            double cost = 4 + std::max(0, size-62) * .22 + std::max(0, span-5300) * .006 +
                          std::max(0, 840-available) * .04 + std::max(0, 5-size) * .75 +
                          std::max(0., size * 1000. / std::max(300, available) - 24) * .23 + pauses;
            if (j < n) cost += breakCost(words, j, words[j].start - last.end);
            for (int k = i+1; k < j; ++k)
                if (words[k].start - words[i].start >= 680 && words[k-1].sentence() &&
                    (span >= 2000 || size > 32 || words[k].start - words[k-1].end > 180)) cost += 9;
            // Speakers can share a cue, but only with whole sentences.
            if (turnEnd(words, i, j) < j)
                cost += (j < n && !last.sentence() ? 8 : 0) + (i && !words[i-1].sentence() ? 8 : 0) +
                        (dialogue(words, i, j).count('\n') > 1 ? 8 : 0);
            if (cost + best[j] < best[i]) {
                best[i] = cost + best[j];
                next[i] = j;
            }
        }
    }
    for (int i = 0; i < n; i = next[i]) {
        const int size = width(words, i, next[i]);
        out.append({words[i].start, words[next[i]-1].end, size, dialogue(words, i, next[i]), true});
    }
}

// Weighted isotonic regression. Remove the minimum reading times, pool
// adjacent out-of-order starts, then add the reading times back. This shares
// a tight exchange between both speakers without pushing every reply later.
bool fit(QList<Phrase> &parts, int duration) {
    struct Block { int first, last; double weight, sum; };
    QList<Block> blocks;
    QList<int> offsets;
    int offset = 0;
    for (int i = 0; i < parts.size(); ++i) {
        const auto &p = parts[i];
        const double weight = p.aligned ? std::min(2., .6 + p.width / 30.) : 8.;
        offsets.append(offset);
        blocks.append({i, i, weight, (p.start - offset) * weight});
        const int reading = std::max({760, std::min(1480, 630 + p.width * 10), std::min(2160, p.width * 32 + 40)});
        offset += p.aligned ? reading : std::min(reading, p.end - p.start);
        while (blocks.size() >= 2) {
            auto &left = blocks[blocks.size()-2];
            const auto right = blocks.last();
            if (left.sum / left.weight <= right.sum / right.weight) break;
            left.last = right.last;
            left.sum += right.sum;
            left.weight += right.weight;
            blocks.removeLast();
        }
    }
    if (offset > duration) return false;
    for (const auto &b : blocks)
        for (int i = b.first; i <= b.last; ++i)
            parts[i].start = std::clamp(qRound(b.sum / b.weight), 0, duration - offset) + offsets[i];
    return true;
}
}

bool endsSentence(const QString &word) {
    static const QRegularExpression endMark(R"([.?!…。？！؟۔।]["”'」』]?$)");
    static const QRegularExpression abbreviation(R"(^(?:[A-Z]|[Mm][rs]|[Mm]rs|[Dd]r|[Jj]r|[Ss]t|[Vv]s|[Pp]rof|[Ss]ra?|[Ss]rta|[Dd]ra|[Uu]ds?|[Uu]\.[Ss]|[ap]\.m)\.$)");
    return word.contains(endMark) && !word.contains(abbreviation);
}

Segments layout(const Segments &lines, int duration) {
    QList<Phrase> parts;
    Segments fallback;
    for (const auto &line : lines) {
        const int start = std::max(0, line.start), end = std::min(duration, line.end);
        const auto text = line.text.simplified();
        if (text.isEmpty() || start >= end) continue;
        auto words = wordsFor(line);
        fallback.append({start, end, line.turns.isEmpty() ? text : dialogue(words, 0, int(words.size())), {}});
        if (!align(words, line)) {
            // Unreliable word times still permit wrapping a long line.
            const auto size = width(words, 0, int(words.size()));
            const auto raw = words.isEmpty() ? text : dialogue(words, 0, int(words.size()));
            parts.append({start, end, size, raw, false});
            continue;
        }
        split(words, parts);
    }
    if (!fit(parts, duration)) return fallback;
    Segments result;
    for (int i = 0; i < parts.size(); ++i) {
        const auto &p = parts.at(i);
        const int upper = i + 1 < parts.size() ? parts.at(i+1).start - (p.aligned ? 40 : 0) : duration;
        int end = std::min(p.end, upper);
        if (p.aligned) {
            const int target = std::max(p.end + 280, p.start + std::clamp(p.width * 55 + 360, 1080, 5500));
            end = std::min({upper, target, p.start + 7000});
            if (upper - end < 280) end = std::min(upper, p.start + 7000);
        }
        if (p.start >= end) return fallback;
        result.append({p.start, end, p.text, {}});
    }
    return result;
}
}
