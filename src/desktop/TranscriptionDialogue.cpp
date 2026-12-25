#include "TranscriptionDialogue.h"
#include <QRegularExpression>
#include <algorithm>
#include <utility>

namespace TranscriptionCues {
namespace {
// Whisper hears 30 seconds at a time. Leave room for the edges of a line.
constexpr int reach = 28000, before = 200, after = 300;
// The first boundary in a passage has no dialogue behind it to compare with.
constexpr double firstMargin = 1.5;

enum class Script { Marked, Unspaced, Other };

Script scriptOf(const QString &text) {
    int marked = 0, unspaced = 0, other = 0;
    for (const auto c : text) {
        if (!c.isLetter()) continue;
        switch (c.script()) {
        case QChar::Script_Latin: case QChar::Script_Cyrillic: case QChar::Script_Hangul: case QChar::Script_Hebrew:
            ++marked; break;
        case QChar::Script_Han: case QChar::Script_Hiragana: case QChar::Script_Katakana: case QChar::Script_Thai:
        case QChar::Script_Lao: case QChar::Script_Khmer: case QChar::Script_Myanmar:
            ++unspaced; break;
        default: ++other;
        }
    }
    if (unspaced > marked && unspaced > other) return Script::Unspaced;
    return marked > other ? Script::Marked : Script::Other;
}

bool spoken(const QString &text) {
    return std::any_of(text.cbegin(), text.cend(), [](QChar c) { return c.isLetterOrNumber(); });
}

bool has(const QString &text, const QRegularExpression &pattern) { return text.contains(pattern); }

struct Unit {
    int line;
    qsizetype at;
    QString text;
    // Where Whisper wrote a dash of its own before the text.
    qsizetype dash = -1;

    qsizetype start() const { return dash < 0 ? at : dash; }
};

// Words where spaces separate them. Elsewhere, the phrases between spaces
// and sentence marks, because those are the only places a turn can be told.
QList<Unit> unitsOf(const Segments &lines, int line) {
    static const QRegularExpression words(R"(\S+)", QRegularExpression::UseUnicodePropertiesOption);
    static const QRegularExpression phrases(R"([^\s。？！?!…]*[。？！?!…]+["”'」』）)]*|[^\s。？！?!…]+)",
                                            QRegularExpression::UseUnicodePropertiesOption);
    static const QRegularExpression dashes("^[-–—]+$"), attached(R"(^[-–—][\p{L}¿¡"“«「])");
    static const QRegularExpression finished(R"([.?!…。？！؟۔।]["”'」』]?$)"), trailing(R"((?:\.\.|…)["”'」』]?$)");
    const auto &text = lines[line].text;
    QList<Unit> units;
    qsizetype dash = -1;
    auto matches = (scriptOf(text) == Script::Unspaced ? phrases : words).globalMatch(text);
    while (matches.hasNext()) {
        const auto m = matches.next();
        // Whisper sometimes writes the dash itself. Keep it with its sentence.
        const bool starts = units.isEmpty() || has(units.last().text, finished);
        if (has(m.captured(), dashes) && starts) {
            dash = m.capturedStart();
            continue;
        }
        auto at = m.capturedStart();
        auto word = m.captured();
        // After trailing dots, "—well" can be the same speaker picking up again.
        if (dash < 0 && starts && has(word, attached) && (units.isEmpty() || !has(units.last().text, trailing))) {
            dash = at++;
            word.remove(0, 1);
        }
        units.append({line, at, word, dash});
        dash = -1;
    }
    return units;
}

struct Edit { qsizetype at, removed; QString inserted; };

// Keep the token bytes equal to the text so the word times still apply.
void apply(Segment &line, QList<Edit> edits, QList<int> turns) {
    std::stable_sort(edits.begin(), edits.end(), [](const Edit &a, const Edit &b) {
        return std::pair(a.at, a.removed) < std::pair(b.at, b.removed);
    });
    QByteArray joined;
    for (const auto &token : line.tokens) joined += token.bytes;
    const bool timed = !joined.isEmpty() && joined == line.text.toUtf8();
    for (auto &turn : turns) {
        const auto original = turn;
        for (const auto &edit : edits)
            if (edit.at < original) turn += int(edit.inserted.size() - edit.removed);
    }
    for (auto edit = edits.crbegin(); edit != edits.crend(); ++edit) {
        if (timed) {
            auto from = QStringView(line.text).first(edit->at).toUtf8().size();
            auto left = QStringView(line.text).mid(edit->at, edit->removed).toUtf8().size();
            auto inserted = edit->inserted.toUtf8();
            for (auto &token : line.tokens) {
                if (from > token.bytes.size() || (left && from == token.bytes.size())) {
                    from -= token.bytes.size();
                    continue;
                }
                const auto count = std::min(left, token.bytes.size() - from);
                token.bytes.replace(from, count, inserted);
                inserted.clear();
                left -= count;
                from = 0;
                if (!left) break;
            }
        }
        line.text.replace(edit->at, edit->removed, edit->inserted);
    }
    line.turns = turns;
}

// The letter a capital would go on, or -1 for a number or a mark.
qsizetype initial(const QString &word) {
    const auto it = std::find_if(word.cbegin(), word.cend(), [](QChar c) { return c.isLetterOrNumber(); });
    return it != word.cend() && it->isLetter() ? it - word.cbegin() : -1;
}

const QString question = QChar(0xbf), exclamation = QChar(0xa1);

// Up to 30 seconds of the transcript, read back to the listener word by word.
struct Passage {
    Segments &lines;
    QList<bool> &done;
    Listener &listener;
    const QByteArray &language;
    const bool spanish = language == "es";
    QList<Unit> units;
    QList<QList<Edit>> edits;
    QList<QList<int>> turns;
    int boundaries = 0;
    // Whether the last word ended a sentence, or anything a mark can follow.
    bool sentence = false, clause = true;
    // The Spanish mark waiting for its other half, and where the sentence started.
    QString opened;
    qsizetype openedAt = 0, sentenceAt = 0;

    bool bare(const Unit &unit) const {
        static const QRegularExpression marks("[.?!…。？！؟۔।]");
        const auto &text = lines[unit.line].text;
        return !done[unit.line] && !has(text, marks) && scriptOf(text) == Script::Marked;
    }

    bool hear(int first, int last) {
        for (int i = first; i <= last; ++i) units += unitsOf(lines, i);
        const auto known = units.size();
        // The next word shows whether the last sentence goes on.
        if (last + 1 < lines.size() && lines[last + 1].start - lines[last].end < 2000)
            units += unitsOf(lines, last + 1).mid(0, 1);
        const int start = std::max(0, lines[first].start - before);
        if (!known || !listener.open(start, std::min(lines[last].end + after, start + 30000)) ||
            !listener.say(" -")) return false;
        edits.resize(lines.size());
        turns.resize(lines.size());
        for (qsizetype i = 0; i < known; ++i)
            if (!follow(i)) return false;
        unopen();
        for (int i = first; i <= last; ++i) {
            if (done[i]) continue;
            finish(i);
            done[i] = true;
        }
        return true;
    }

    QString capitalized(const QString &word) const {
        const auto at = initial(word);
        if (at < 0) return word;
        const bool dotted = word[at] == 'i' && (language == "tr" || language == "az");
        return QString(word).replace(at, 1, dotted ? QChar(0x130) : word[at].toUpper());
    }

    // How likely the same speaker is to go on with this word.
    double expected(const Unit &unit, const QString &lead) {
        double best = listener.chance(lead + unit.text);
        if (lead.isEmpty() || scriptOf(unit.text) == Script::Unspaced)
            best = std::max(best, listener.chance(lead.isEmpty() ? ' ' + unit.text : unit.text));
        if (!bare(unit)) return best;
        best = std::max(best, listener.chance(lead + capitalized(unit.text)));
        if (spanish && opened.isEmpty())
            best = std::max({best, listener.chance(' ' + question), listener.chance(' ' + exclamation)});
        return best;
    }

    bool follow(qsizetype i) {
        const auto &unit = units[i];
        const auto &text = lines[unit.line].text;
        const bool inside = i && units[i-1].line == unit.line, plain = bare(unit);
        const bool phrase = inside && scriptOf(text) == Script::Unspaced;
        QString lead = phrase && !text.at(unit.at - 1).isSpace() ? "" : " ";
        if (i && (sentence || phrase || unit.dash >= 0)) {
            const double margin = listener.margin() + (boundaries++ ? 0 : firstMargin);
            if (unit.dash >= 0 || listener.chance(" -") - expected(unit, lead) > margin) {
                if (inside && !done[unit.line]) turns[unit.line].append(int(unit.start()));
                if (!listener.say(" -")) return false;
                lead = " ";
            }
        }
        if (sentence || !i) sentenceAt = i;
        if (!plain || enclosed(i)) unopen();
        else if (spanish && clause && opened.isEmpty()) {
            const double word = std::max(listener.chance(' ' + unit.text), listener.chance(' ' + capitalized(unit.text)));
            const double asks = listener.chance(' ' + question), exclaims = listener.chance(' ' + exclamation);
            if (std::max(asks, exclaims) > word) {
                opened = asks > exclaims ? question : exclamation;
                openedAt = i;
                edits[unit.line].append({unit.at, 0, opened});
                if (!listener.say(' ' + opened)) return false;
                lead.clear();
            }
        }
        auto word = unit.text;
        // Whisper drops capitals and marks together. A line that kept some
        // capitals can need one only where a new sentence starts. Change just
        // that letter, because each token of the word has its own time.
        const auto letter = initial(word);
        if (plain && letter > 0) {
            if (!listener.say(lead + word.first(letter))) return false;
            lead.clear();
            word = word.mid(letter);
        }
        const auto capital = capitalized(word);
        if (plain && word != capital &&
            (sentence || text == text.toLower()) &&
            listener.chance(lead + capital) > listener.chance(lead + word) - (sentence ? 2 : 0)) {
            word = capital;
            edits[unit.line].append({unit.at + letter, 1, word.first(1)});
        }
        if (!listener.say(lead + word)) return false;
        sentence = endsSentence(word);
        clause = sentence || !word.back().isLetterOrNumber();
        return !plain || clause || !spoken(word) || punctuate(i, word);
    }

    bool punctuate(qsizetype i, const QString &word) {
        const bool more = i + 1 < units.size();
        if (more && !spoken(units[i+1].text)) return true;
        double best = more ? expected(units[i+1], " ") : listener.chance({});
        QString mark;
        for (const QString &option : {".", "?", "!", ","})
            if (const auto chance = listener.chance(option); chance > best && (more || option != ",")) {
                best = chance;
                mark = option;
            }
        if (mark.isEmpty()) return true;
        static const QRegularExpression abbreviation("^(?:sra?|srta|dra|uds?|avd?a?|prov|núm)\\.$");
        sentence = endsSentence(word + mark) && !(spanish && has(word + mark, abbreviation));
        clause = true;
        if (!opened.isEmpty() && (mark == "?" || mark == "!")) {
            mark = opened == question ? "?" : "!";
            opened.clear();
        } else if (sentence && !opened.isEmpty()) {
            unopen();
        } else if (spanish && (mark == "?" || mark == "!") && !enclosed(i)) {
            auto from = sentenceAt;
            while (!bare(units[from])) ++from;
            edits[units[from].line].append({units[from].at, 0, mark == "?" ? question : exclamation});
        }
        edits[units[i].line].append({units[i].at + units[i].text.size(), 0, mark});
        return listener.say(mark);
    }

    // Whether Whisper wrote an opening mark of its own in this sentence.
    bool enclosed(qsizetype last) const {
        return std::any_of(units.cbegin() + sentenceAt, units.cbegin() + last + 1, [](const Unit &unit) {
            return unit.text.contains(question) || unit.text.contains(exclamation);
        });
    }

    void unopen() {
        if (opened.isEmpty()) return;
        edits[units[openedAt].line].removeIf([&](const Edit &edit) {
            return edit.at == units[openedAt].at && edit.inserted == opened;
        });
        opened.clear();
    }

    // Layout writes the dashes, so take out any that Whisper wrote itself.
    void finish(int line) {
        if (!turns[line].isEmpty())
            for (const auto &unit : units)
                if (unit.line == line && unit.dash >= 0) edits[line].append({unit.dash, unit.at - unit.dash, {}});
        apply(lines[line], edits[line], turns[line]);
    }
};

// Listening again costs as much as transcribing the passage. Do it for bare
// lines, and for sentences that would otherwise end up sharing a cue.
bool useful(const Segments &lines, int line) {
    static const QRegularExpression marks("[.?!…,。？！、，؟۔।]");
    const auto &whole = lines[line];
    if (whole.start >= whole.end || unitsOf(lines, line).size() < 2) return false;
    const auto script = scriptOf(whole.text);
    if (script == Script::Marked && !has(whole.text, marks)) return true;
    const auto cues = layout({whole}, whole.end + 3000);
    for (int i = 0; i < cues.size(); ++i) {
        const auto units = unitsOf(cues, i);
        for (int j = 1; j < units.size(); ++j)
            if (script == Script::Unspaced || units[j].dash >= 0 || endsSentence(units[j-1].text)) return true;
    }
    return false;
}
}

void annotate(Segments &lines, const QByteArray &language, Listener &listener, const std::function<void(int)> &progress) {
    const int count = int(lines.size());
    QList<bool> done(count, false), wanted;
    for (int i = 0; i < count; ++i) wanted.append(useful(lines, i));
    for (int i = 0; i < count; ++i) {
        if (progress) progress(i * 100 / count);
        if (!wanted[i] || done[i]) continue;
        int first = i, last = i;
        while (first > 0 && lines[first].start - lines[first-1].end < 3000 &&
               lines[i].start - lines[first-1].start <= 5000 &&
               lines[i].end - lines[first-1].start <= reach) --first;
        for (int j = i + 1; j < count && lines[j].end - lines[first].start <= reach; ++j)
            if (wanted[j]) last = j;
        if (lines[last].end - lines[first].start > reach + 1500) continue;
        const auto hear = [&](int end) { return Passage{lines, done, listener, language}.hear(first, end); };
        if (hear(last)) continue;
        // A dense passage can outgrow the decoder. Try half of it, then leave it as it is.
        const int half = i + (last - i) / 2;
        if (half == last || !hear(half)) i = half;
    }
}
}
