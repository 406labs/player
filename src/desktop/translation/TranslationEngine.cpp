#include "TranslationEngine.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <algorithm>

namespace TranslationEngine {
namespace {
struct Line { QString id, text; };
using Lines = QList<Line>;

QString quote(const QString &s) {
    const auto array = QJsonDocument(QJsonArray{s}).toJson(QJsonDocument::Compact);
    return QString::fromUtf8(array.mid(1, array.size() - 2));
}

QString prompt(const Lines &lines, const QString &from, const QString &to) {
    const auto language = from.isEmpty() ? QString() : from + " ";
    if (lines.size() == 1)
        return QStringLiteral("Translate this %1film subtitle into %2. Output only the translated dialogue "
                              "without any explanation.\n\n").arg(language, to) + lines.first().text;
    QStringList pairs;
    for (const auto &line : lines) pairs << quote(line.id) + ':' + quote(line.text);
    return QStringLiteral(
        "Translate these %1movie subtitles into %2.\n\n[Source]\n{%3}\n\n[Constraints]\n"
        "1. [Hard Constraint] Preserve the JSON object, all keys, and their order. Each entry is one subtitle. "
        "Translate only its value. Keep every translation under its original key.\n"
        "2. [Note] Use short, natural spoken dialogue. Use neighbouring lines for context. Retain names.\n\n"
        "Return only the translated JSON object.").arg(language, to, pairs.join(','));
}

// QJsonObject sorts keys and collapses duplicates. Check the key sequence on
// the wire before unescaping each value with Qt's JSON parser.
QStringList parse(QString raw, const Lines &lines) {
    raw = raw.trimmed();
    if (lines.size() == 1) return {raw.simplified()};
    if (raw.startsWith("```") && raw.endsWith("```")) {
        raw = raw.mid(3, raw.size() - 6).trimmed();
        if (raw.startsWith("json", Qt::CaseInsensitive)) raw = raw.mid(4).trimmed();
    }
    if (!raw.startsWith('{')) return {};
    static const QRegularExpression pair(R"json(\s*"([0-9.]+)"\s*:\s*("(?:[^"\\]++|\\.)*+")\s*([,}]))json");
    qsizetype pos = 1;
    QStringList values;
    for (const auto &line : lines) {
        const auto m = pair.match(raw, pos, QRegularExpression::NormalMatch, QRegularExpression::AnchorAtOffsetMatchOption);
        if (!m.hasMatch() || m.captured(1) != line.id) return {};
        const auto value = QJsonDocument::fromJson("[" + m.captured(2).toUtf8() + "]").array();
        if (value.size() != 1 || !value.first().isString()) return {};
        values << value.first().toString().simplified();
        if ((m.captured(3) == "}") != (values.size() == lines.size())) return {};
        pos = m.capturedEnd();
    }
    return pos == raw.size() ? values : QStringList{};
}

bool acceptable(const QString &input, const QString &output) {
    static const QRegularExpression invalid(R"([\x00-\x1f\x{fffd}]|-->|<[^>]+>|\{\\|```|(.{4,30})\1{3,})");
    if (output.isEmpty() || output.size() > std::max<qsizetype>(120, input.size() * 5 + 40) ||
        invalid.match(output).hasMatch() || output.startsWith('{')) return false;
    return input.count(' ') < 3 || input.compare(output, Qt::CaseInsensitive) != 0;
}

QStringList run(const Lines &lines, const QString &from, const QString &to, const Generate &generate) {
    const auto request = prompt(lines, from, to);
    const int limit = std::clamp<int>(int(request.toUtf8().size() + lines.size() * 14), 74, 960);
    auto values = parse(generate(request, limit), lines);
    if (lines.size() == 1) {
        const auto &text = lines.first().text;
        if (acceptable(text, values.first())) return values;
        const auto retry = generate("Translate to " + to + " and give only the result:\n" + text, limit).simplified();
        return {acceptable(text, retry) ? retry : QString()};
    }
    if (values.isEmpty()) {
        const auto mid = lines.size() / 2;
        return run(lines.mid(0, mid), from, to, generate) + run(lines.mid(mid), from, to, generate);
    }
    for (qsizetype i = 0; i < lines.size(); ++i) {
        if (!acceptable(lines[i].text, values[i]))
            values[i] = run({lines[i]}, from, to, generate).first();
    }
    return values;
}
}

Result translate(const QList<QStringList> &source, const QString &from, const QString &to,
                 const Generate &generate, const Progress &progress) {
    Result result;
    for (qsizetype start = 0; start < source.size();) {
        Lines lines;
        auto end = start;
        while (end < source.size() && lines.size() + source[end].size() <= 12) {
            const auto &cue = source[end];
            for (qsizetype i = 0; i < cue.size(); ++i) {
                QString id = QString::number(end + 1);
                if (cue.size() > 1) id += "." + QString::number(i + 1);
                lines.append({id, cue[i]});
            }
            ++end;
        }
        if (lines.isEmpty()) return {};
        const auto values = run(lines, from, to, generate);
        qsizetype at = 0;
        for (auto i = start; i < end; ++i) {
            const auto parts = values.mid(at, source[i].size());
            // Keep an entire exchange together when one turn fails.
            if (parts.contains(QString())) {
                result.cues << source[i];
                ++result.retained;
            } else result.cues << parts;
            at += source[i].size();
        }
        start = end;
        progress(int(start * 100 / source.size()));
    }
    return result;
}
}
