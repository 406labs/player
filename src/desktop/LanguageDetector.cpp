#include "LanguageDetector.h"
#include <QRegularExpression>
#include <algorithm>
#include <cmath>
#include <compact_lang_det.h>
#include <encodings.h>

namespace {
// Words that aren't names, in subtitles long enough to judge.
constexpr int enoughWords = 30;
// Other languages have to be in more than this much of a film to be looked for.
constexpr float present = .04f;
// Similar languages share many lines. A scene in another language has at least this many words,
// and is this much likelier to be in that one than in the film's main language.
constexpr int sceneWords = 10;
constexpr float clearly = 40;

QString plain(const QString &cue) {
    static const QRegularExpression marks(R"(<[^>]*>|\{[^}]*\}|\\[Nnh])"), edges(R"(^[\s"–-]+|[\s"–-]+$)");
    return QString(cue).replace(marks, " ").simplified().remove(edges);
}

// A long line says more, up to a point.
float weight(const QString &line) { return float(std::min<qsizetype>(line.size(), 40)); }

// Names are the same in every language, so capitalized words don't count. Some languages have
// no capitals, and some write a sentence as one long word.
int words(const QString &line) {
    static const QRegularExpression pattern(R"(\p{L}[\p{L}\p{M}]*(?:'\p{L}[\p{L}\p{M}]*)?)");
    int count = 0;
    for (auto it = pattern.globalMatch(line); it.hasNext();) {
        const auto word = it.next().captured();
        if (word.front().isUpper() || word.front().isTitleCase()) continue;
        count += word.front().isLower() ? 1 : 1 + int(word.size()) / 6;
    }
    return count;
}

QString nameOf(const QString &text) {
    if (!CLD2::isDataLoaded()) return {};
    CLD2::Language found[3];
    int percent[3], bytes = 0;
    double score[3];
    bool sure = false;
    const auto utf8 = text.toUtf8();
    const CLD2::CLDHints hints{nullptr, nullptr, CLD2::UNKNOWN_ENCODING, CLD2::UNKNOWN_LANGUAGE};
    CLD2::ExtDetectLanguageSummary(utf8.constData(), int(utf8.size()), true, &hints, CLD2::kCLDFlagBestEffort, found, percent, score,
                                   nullptr, &bytes, &sure);
    if (!sure || found[0] == CLD2::UNKNOWN_LANGUAGE) return {};
    const auto code = QString::fromLatin1(CLD2::LanguageCode(found[0]));
    // Older codes, and written forms of one language.
    if (code == "iw") return QStringLiteral("he");
    if (code == "nn" || code == "nb") return QStringLiteral("no");
    return code.section('-', 0, 0);
}
}

LanguageDetector::LanguageDetector(QStringList codes, Rate rate, Name name)
    : codes(std::move(codes)), rate(std::move(rate)), name(std::move(name)) {}

LanguageDetector::~LanguageDetector() {
    if (!tables.isEmpty()) CLD2::unloadData();
}

bool LanguageDetector::load(const QByteArray &file, const QByteArray &data) {
    if (!tables.isEmpty()) CLD2::unloadData();
    tables.clear();
    rate = {};
    name = {};
    if (!model.load(file)) return false;
    CLD2::loadDataFromRawAddress(data.constData(), quint32(data.size()));
    if (!CLD2::isDataLoaded()) return false;
    tables = data;
    codes = model.languages();
    rate = [this](const QString &line) { return model.rate(line); };
    name = nameOf;
    return true;
}

QString LanguageDetector::detect(const QStringList &cues) const {
    if (!ready()) return {};
    std::vector<float> total(size_t(codes.size()));
    QStringList lines;
    int evidence = 0;
    for (const auto &cue : cues) {
        const auto line = plain(cue);
        const auto rated = rate(line);
        if (rated.empty() || !std::any_of(line.cbegin(), line.cend(), [](QChar c) { return c.isLetter(); })) continue;
        for (size_t i = 0; i < total.size(); ++i) total[i] += rated[i] * weight(line);
        evidence += words(line);
        lines << line;
    }
    if (evidence < enoughWords) return {};
    const auto &likely = codes[std::max_element(total.cbegin(), total.cend()) - total.cbegin()];
    return name(lines.join(' ')) == likely ? likely : QString();
}

QStringList LanguageDetector::each(const QStringList &cues) const {
    if (!ready() || cues.isEmpty()) return QStringList(cues.size());
    struct Line { QString text; std::vector<float> rated; float weight = 0; };
    std::vector<Line> lines(size_t(cues.size()));
    std::vector<float> total(size_t(codes.size()));
    float all = 0;
    for (size_t i = 0; i < lines.size(); ++i) {
        auto &line = lines[i];
        line.text = plain(cues[qsizetype(i)]);
        line.rated = rate(line.text);
        if (line.rated.empty()) continue;
        line.weight = weight(line.text) / 40;
        for (size_t code = 0; code < total.size(); ++code) total[code] += line.rated[code] * line.weight;
        all += line.weight;
    }
    std::vector<size_t> spoken;
    for (size_t code = 0; code < total.size(); ++code) if (all > 0 && total[code] >= present * all) spoken.push_back(code);
    if (spoken.empty()) return QStringList(cues.size());
    // A single line is easily misread. Changing the language has a price, so a line counts as
    // another language only if it or its neighbors say so clearly.
    std::vector<float> best(spoken.size());
    std::vector<std::vector<size_t>> before;
    const auto leader = [&] { return size_t(std::max_element(best.cbegin(), best.cend()) - best.cbegin()); };
    for (const auto &line : lines) {
        const auto top = leader();
        const float change = best[top] - 1;
        std::vector<size_t> from(spoken.size());
        for (size_t i = 0; i < spoken.size(); ++i) {
            from[i] = best[i] >= change ? i : top;
            best[i] = std::max(best[i], change);
            if (!line.rated.empty()) best[i] += line.weight * std::log(std::max(line.rated[spoken[i]], .01f));
        }
        before.push_back(std::move(from));
    }
    std::vector<size_t> path(lines.size());
    auto at = leader();
    for (size_t i = lines.size(); i-- > 0;) {
        path[i] = at;
        at = before[i][at];
    }
    std::vector<float> length(spoken.size());
    for (size_t i = 0; i < lines.size(); ++i) length[path[i]] += lines[i].weight;
    const auto main = size_t(std::max_element(length.cbegin(), length.cend()) - length.cbegin());
    for (size_t start = 0, end = 0; start < lines.size(); start = end) {
        float theirs = 0, ours = 0;
        int evidence = 0;
        for (; end < lines.size() && path[end] == path[start]; ++end) {
            const auto &line = lines[end];
            if (line.rated.empty()) continue;
            theirs += line.weight * line.rated[spoken[path[start]]];
            ours += line.weight * line.rated[spoken[main]];
            evidence += words(line.text);
        }
        if (path[start] != main && (evidence < sceneWords || theirs < clearly * ours))
            std::fill(path.begin() + qsizetype(start), path.begin() + qsizetype(end), main);
    }
    // The other detector has to agree on each language, from all of its lines together.
    QStringList names;
    for (size_t i = 0; i < spoken.size(); ++i) {
        QStringList part;
        for (size_t line = 0; line < lines.size(); ++line) if (path[line] == i) part << lines[line].text;
        const auto &code = codes[qsizetype(spoken[i])];
        names << (!part.isEmpty() && name(part.join(' ')) == code ? code : QString());
    }
    QStringList result;
    for (const auto i : path) result << names[qsizetype(i)];
    return result;
}
