#include "TranscriptionCues.h"
#include "PlaybackStore.h"
#include <QRegularExpression>
#include <QSet>
#include <algorithm>

namespace TranscriptionCues {
QList<int> beams(const QByteArray &language, bool enhanced) {
    return enhanced ? QList<int>{5, 8} : QList<int>{language == "ja" ? 8 : 5};
}

namespace {
QString normalized(const QString &text) {
    static const QRegularExpression noise(R"([\p{P}\p{Z}\s_]+)");
    return text.normalized(QString::NormalizationForm_KC).toCaseFolded().remove(noise);
}

bool candidate(const Segment &line) {
    if (line.end - line.start < 300 || line.end - line.start > 7000) return false;
    const auto key = normalized(line.text);
    const auto points = key.toUcs4();
    static const QRegularExpression loop(R"((.)\1{3,}|(.{2,12})\2{2,})");
    return QSet<char32_t>(points.cbegin(), points.cend()).size() >= 3 && !loop.match(key).hasMatch();
}

bool fits(const Segments &group, const QSet<QString> &edges) {
    if (group.size() < 3) return false;
    QSet<QString> unique;
    QString previous;
    int end = -1;
    for (const auto &line : group) {
        const auto key = normalized(line.text);
        if (key == previous || line.start < end || edges.contains(key)) return false;
        unique.insert(key);
        previous = key;
        end = line.end;
    }
    return unique.size() >= 3;
}

Segments fillGaps(const Segments &primary, const Segments &alternate) {
    Segments out;
    for (int i = 0; i < primary.size(); ++i) {
        out.append(primary[i]);
        if (i + 1 >= primary.size()) break;
        const int start = primary[i].end, end = primary[i+1].start;
        if (end - start < 20000) continue;
        QSet<QString> edges;
        for (const auto &line : primary)
            if (line.end >= start - 2000 && line.start <= end + 2000) edges.insert(normalized(line.text));
        Segments group;
        auto flush = [&] {
            if (fits(group, edges)) out.append(group);
            group.clear();
        };
        for (auto line : alternate) {
            if (line.start < start - 1000 || line.end > end + 1000 || !candidate(line)) continue;
            line.start = std::max(line.start, start);
            line.end = std::min(line.end, end);
            if (line.end - line.start < 300) continue;
            if (!group.isEmpty() && line.start - group.last().end > 1500) flush();
            group.append(std::move(line));
        }
        flush();
    }
    return out;
}

QString timestamp(int ms) {
    return QString::asprintf("%02d:%02d:%02d,%03d", ms / 3600000, ms / 60000 % 60, ms / 1000 % 60, ms % 1000);
}
}

Enhanced enhance(const Segments &primary, const Segments &alternate,
                 const std::function<Speech(int, int)> &speech) {
    const auto merged = fillGaps(primary, alternate);
    Enhanced result;
    result.added = int(merged.size() - primary.size());
    // A final zero-length copy can establish the repetition. Leave it in
    // place until the run has been checked for speech.
    for (int i = 0; i < merged.size();) {
        const auto key = normalized(merged[i].text);
        int j = i + 1;
        while (j < merged.size() && merged[j].start - merged[j-1].end <= 400 &&
               normalized(merged[j].text) == key) ++j;
        const int start = merged[i].start, end = merged[j-1].end;
        if (!key.isEmpty() && j - i >= 3 && end - start >= 10000) {
            const auto status = speech(std::max(0, start - 1000), end + 1000);
            if (status == Speech::Absent) {
                result.removed += j - i;
                i = j;
                continue;
            }
            if (status == Speech::Unknown) result.warning = true;
        }
        while (i < j) result.lines.append(merged[i++]);
    }
    return result;
}

QByteArray render(const Segments &lines) {
    QString output;
    int count = 0;
    for (const auto &line : lines) {
        if (line.text.trimmed().isEmpty() || line.start >= line.end) continue;
        output += QString::number(++count) + '\n' + timestamp(line.start) + " --> " +
                  timestamp(line.end) + '\n' + line.text + "\n\n";
    }
    return output.toUtf8();
}

bool valid(const QByteArray &srt, int duration) {
    if (srt.isEmpty() || srt.size() > maxBytes || !srt.isValidUtf8() || srt.contains('\0') ||
        srt.contains("\xef\xbf\xbd")) return false;
    const auto cues = SubtitleTiming::parseSrt(srt);
    Segments lines;
    int previous = 0;
    for (const auto &cue : cues) {
        if (cue.end * 1000 > duration + .5) return false;
        const int start = qRound(cue.start * 1000), end = qRound(cue.end * 1000);
        if (start < previous || start >= end) return false;
        lines.append({start, end, cue.text, {}});
        previous = end;
    }
    // The player is permissive when reading hand-edited files. A generated
    // file must round-trip exactly, including numbering and the last block.
    return !lines.isEmpty() && render(lines) == srt;
}
}
