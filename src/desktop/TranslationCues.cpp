#include "TranslationCues.h"
#include <QJsonDocument>
#include <QRegularExpression>

namespace {
QStringList dialogue(QString text) {
    static const QRegularExpression markup(R"(<[^>]+>|\{\\[^}]*\})");
    text.remove(markup).replace("&lt;", "<").replace("&gt;", ">").replace("&amp;", "&");
    // A line wrap isn't evidence of a new speaker. Split only dialogue turns
    // explicitly marked in the selected text, keeping their shared interval.
    static const QRegularExpression turn(R"((?:^|\n)\s*[-–—]\s*(?=\S))");
    QStringList parts;
    auto matches = turn.globalMatch(text);
    qsizetype at = -1;
    while (matches.hasNext()) {
        const auto m = matches.next();
        if (at < 0 && !text.left(m.capturedStart()).trimmed().isEmpty()) break;
        if (at >= 0) parts << text.mid(at, m.capturedStart() - at).simplified();
        at = m.capturedEnd();
    }
    if (parts.isEmpty() || parts.size() >= 12) return {text.simplified()};
    parts << text.mid(at).simplified();
    return parts;
}

QString formatLine(QString line, const QString &target) {
    // Japanese quotation marks can survive a Spanish translation and show
    // up as missing glyphs on systems without CJK fonts.
    if (target == "es") {
        line.replace("「", "«").replace("」", "»").replace("『", "“").replace("』", "”")
            .replace("、", ",").replace("。", ".").replace("！", "!").replace("？", "?");
        static const QRegularExpression opening(R"(([\p{L}\p{N}])([«“]))"), closing(R"(([»”])([\p{L}\p{N}]))");
        line.replace(opening, "\\1 \\2").replace(closing, "\\1 \\2");
    }
    return line;
}
}

bool TranslationCues::read(const QByteArray &source) {
    cues.clear();
    kept.clear();
    rows = {};
    const auto parsed = SubtitleTiming::parseSrt(source);
    for (const auto &cue : parsed) {
        const auto parts = dialogue(cue.text);
        if (parts.first().isEmpty()) continue;
        cues.append({cue.start, cue.end, {}});
        rows.append(QJsonArray::fromStringList(parts));
    }
    return !cues.isEmpty() && cues.size() <= 50000;
}

QStringList TranslationCues::lines() const {
    QStringList result;
    for (const auto &row : rows) result << row.toVariant().toStringList().join(' ');
    return result;
}

QByteArray TranslationCues::request() const {
    QJsonArray wanted;
    for (qsizetype i = 0; i < rows.size(); ++i) if (!kept.value(i)) wanted.append(rows[i]);
    return QJsonDocument(wanted).toJson(QJsonDocument::Compact);
}

QByteArray TranslationCues::render(const QByteArray &reply, const QString &target, const SubtitleTiming &timing) const {
    if (!reply.isValidUtf8()) return {};
    const auto translated = QJsonDocument::fromJson(reply).array();
    if (translated.size() != cues.size() - kept.count(true)) return {};
    QJsonArray results;
    for (qsizetype i = 0, next = 0; i < rows.size(); ++i) results.append(kept.value(i) ? rows[i] : translated[next++]);
    auto output = cues;
    static const QRegularExpression invalid(R"([\x00-\x1f\x{fffd}]|-->|<[^>]+>|\{\\)");
    static const QRegularExpression marker(R"(^[-–—]\s+)");
    for (qsizetype i = 0; i < results.size(); ++i) {
        const auto parts = results[i].toArray();
        if (parts.size() != rows[i].toArray().size()) return {};
        QStringList lines;
        for (const auto &part : parts) {
            auto line = part.toString().trimmed();
            if (line.isEmpty() || invalid.match(line).hasMatch()) return {};
            if (parts.size() > 1) line = "– " + line.remove(marker);
            lines << formatLine(line, target);
        }
        output[i].text = lines.join('\n');
    }
    return timing.renderSrt(output);
}
