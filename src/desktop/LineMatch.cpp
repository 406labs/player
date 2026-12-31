#include "LineMatch.h"
#include <QRegularExpression>
#include <QStringTokenizer>
#include <QVarLengthArray>
#include <algorithm>
#include <cmath>
#include <utility>

namespace LineMatch {
QString plain(QString text) {
    static const QRegularExpression markup(R"(<[^>]+>|\{\\[^}]*\})");
    return text.remove(markup).replace("&lt;", "<").replace("&gt;", ">").replace("&amp;", "&").simplified();
}

QString folded(const QString &text) {
    const bool simple = std::all_of(text.cbegin(), text.cend(), [](QChar c) { return c.unicode() < 0x80; });
    const auto value = simple ? text.toLower() : text.normalized(QString::NormalizationForm_D).toCaseFolded();
    QString result;
    result.reserve(value.size());
    bool space = false;
    // Whole seasons go through this, and regular expressions take ten times as long.
    for (qsizetype i = 0; i < value.size(); ++i) {
        char32_t c = value.at(i).unicode();
        if (value.at(i).isHighSurrogate() && i + 1 < value.size() && value.at(i + 1).isLowSurrogate())
            c = QChar::surrogateToUcs4(value.at(i), value.at(i + 1));
        if (c > 0xFFFF) ++i;
        if (QChar::isMark(c)) continue;
        if (!QChar::isLetterOrNumber(c)) {
            space = !result.isEmpty();
            continue;
        }
        if (space) result += ' ';
        space = false;
        result += QChar::fromUcs4(c);
    }
    return result;
}

// Three dots usually lead to the next subtitle, so they don't end a sentence.
static bool endsSentence(QStringView text) {
    static const QString closing = QStringLiteral("\"'”’»«)]}♪♫*_-–— "), enders = QStringLiteral(".?!؟。！？｡।։።");
    while (!text.isEmpty() && closing.contains(text.back())) text.chop(1);
    return !text.isEmpty() && enders.contains(text.back()) && !text.endsWith(QStringLiteral(".."));
}

Line line(double start, double end, const QString &text) {
    return {start, end, text, folded(text), !endsSentence(text)};
}

Lines::Lines(const QList<Line> &lines) {
    qsizetype letters = 0, bytes = 0;
    for (const auto &line : lines) {
        letters += line.folded.size();
        bytes += line.text.toUtf8().size();
    }
    // Growing leaves room for as much again.
    places.reserve(lines.size());
    folded.reserve(letters);
    text.reserve(bytes);
    const auto ms = [](double seconds) { return qint32(std::clamp(std::round(seconds * 1000), 0., 2e9)); };
    for (const auto &line : lines) {
        text += line.text.toUtf8();
        folded += line.folded;
        places.append({ms(line.start), ms(line.end), quint32(text.size()), quint32(folded.size()), line.open});
    }
}

Line Lines::at(qsizetype index) const {
    const auto &place = places.at(index);
    const auto before = index ? places.at(index - 1) : Place{};
    return {place.start / 1000., place.end / 1000., QString::fromUtf8(QByteArrayView(text).sliced(before.text, place.text - before.text)),
            folded.mid(before.folded, place.folded - before.folded), place.open};
}

QList<View> Lines::views() const {
    QList<View> result;
    result.reserve(size());
    qsizetype from = 0;
    for (const auto &place : places) {
        result.append({place.start / 1000., place.end / 1000., QStringView(folded).sliced(from, place.folded - from), place.open});
        from = place.folded;
    }
    return result;
}

// Accept a missing, extra or mistyped character, or a swapped pair.
// Keep short terms literal to avoid swamping the results with false matches.
static bool nearWord(QStringView word, QStringView candidate) {
    if (word.size() < 4 || qAbs(word.size() - candidate.size()) > 1) return false;
    if (word.size() < candidate.size()) std::swap(word, candidate);
    qsizetype i = 0;
    while (i < candidate.size() && word[i] == candidate[i]) ++i;
    if (i == candidate.size()) return true;
    if (word.size() != candidate.size()) return word.sliced(i+1) == candidate.sliced(i);
    if (word.sliced(i+1) == candidate.sliced(i+1)) return true;
    return i+1 < word.size() && word[i] == candidate[i+1] && word[i+1] == candidate[i] &&
           word.sliced(i+2) == candidate.sliced(i+2);
}

Query::Query(const QString &text) : words(folded(text).split(' ', Qt::SkipEmptyParts)) {
    words.removeDuplicates();
}

Query::Fit Query::fit(const QString &word, QStringView line, bool typos) {
    if (line.contains(word)) return Fit::Exact;
    if (typos && word.size() >= 4)
        for (const auto part : qTokenize(line, u' '))
            if (nearWord(word, part)) return Fit::Approximate;
    return Fit::None;
}

QList<Match> Query::find(const QList<View> &lines, bool typos) const {
    QList<Match> found;
    if (words.isEmpty()) return found;
    // Further apart than this, they aren't one sentence any more, whatever the punctuation says.
    constexpr double pause = 3;
    // Which words the line before has, if its sentence can go on in this one.
    QVarLengthArray<Fit, 16> before, here(words.size());
    // The last line that is part of a match.
    qsizetype last = -1;
    for (qsizetype i = 0; i < lines.size(); ++i) {
        const auto &line = lines.at(i);
        for (qsizetype w = 0; w < words.size(); ++w) here[w] = fit(words.at(w), line.folded, typos);
        const auto worst = std::min_element(here.cbegin(), here.cend());
        if (*worst != Fit::None) {
            found.append({i, false, *worst == Fit::Approximate});
            last = i;
        } else if (!before.isEmpty() && last < i - 1) {
            auto both = here;
            for (qsizetype w = 0; w < words.size(); ++w) both[w] = std::max(both[w], before[w]);
            const auto least = std::min_element(both.cbegin(), both.cend());
            if (*least != Fit::None) {
                found.append({i - 1, true, *least == Fit::Approximate});
                last = i;
            }
        }
        const bool goesOn = line.open && i + 1 < lines.size() && lines.at(i + 1).start - line.end <= pause;
        before = goesOn ? here : decltype(before)();
    }
    return found;
}

QString Query::marked(const QString &text) const {
    // Folding can change how many characters there are, so remember where each one came from.
    QString value;
    QList<qsizetype> from;
    for (qsizetype i = 0; i < text.size();) {
        const qsizetype size = text.at(i).isHighSurrogate() && i + 1 < text.size() ? 2 : 1;
        auto part = folded(text.mid(i, size));
        // An accent of its own belongs to the letter before it. Anything else that's gone separates words.
        if (part.isEmpty() && !text.at(i).isMark()) part = " ";
        value += part;
        for (qsizetype k = 0; k < part.size(); ++k) from.append(i);
        i += size;
    }
    from.append(text.size());
    QList<std::pair<qsizetype, qsizetype>> ranges;
    for (const auto &word : words) {
        // "Key" is what was meant, not the end of "monkey", if it's there on its own.
        QList<qsizetype> all, starts;
        for (qsizetype at = value.indexOf(word); at >= 0; at = value.indexOf(word, at + word.size())) {
            all.append(at);
            if (!at || value.at(at - 1) == ' ') starts.append(at);
        }
        for (const auto at : starts.isEmpty() ? all : starts) ranges.append({from.at(at), from.at(at + word.size())});
        if (!all.isEmpty()) continue;
        for (const auto part : qTokenize(value, u' '))
            if (nearWord(word, part)) {
                const auto at = part.data() - value.constData();
                ranges.append({from.at(at), from.at(at + part.size())});
            }
    }
    std::sort(ranges.begin(), ranges.end());
    QString result;
    qsizetype done = 0;
    for (auto [first, last] : ranges) {
        first = std::max(first, done);
        if (last <= first) continue;
        // Only the punctuation between a word and the next letter is left out of the bold part.
        while (last > first && !text.at(last - 1).isLetterOrNumber() && !text.at(last - 1).isMark() && !text.at(last - 1).isSurrogate()) --last;
        result += text.mid(done, first - done).toHtmlEscaped() + "<b>" + text.mid(first, last - first).toHtmlEscaped() + "</b>";
        done = last;
    }
    return result + text.mid(done).toHtmlEscaped();
}
}
