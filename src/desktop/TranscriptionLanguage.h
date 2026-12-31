#pragma once
#include <QLocale>
#include <QRegularExpression>
#include <QStringList>
#include <QVariant>
#include <algorithm>

namespace TranscriptionLanguage {
// Whisper's language tokens, independent of the locale and subtitle preferences.
inline const QStringList &codes() {
    static const auto languages = QStringLiteral(
        "en zh de es ru ko fr ja pt tr pl ca nl ar sv it id hi fi vi he uk el ms cs ro da hu ta no th ur hr bg "
        "lt la mi ml cy sk te fa lv bn sr az sl kn et mk br eu is hy ne mn bs kk sq sw gl mr pa si km sn yo so "
        "af oc ka be tg sd gu am yi lo uz fo ht ps tk nn mt sa lb my bo tl mg as tt haw ln ha ba jw su yue").split(' ');
    return languages;
}

inline QString tag(QString value) {
    value = value.toLower().trimmed();
    static const QRegularExpression single("^[a-z]{2,3}(?:[-_][a-z0-9]{2,8})*$");
    if (!single.match(value).hasMatch()) return {};
    value = value.replace('_', '-').section('-', 0, 0);
    if (codes().contains(value)) return value;
    if (value == "jv" || value == "jav") return "jw";
    if (value == "tgl" || value == "fil") return "tl";
    if (value == "nor" || value == "nb" || value == "nob") return "no";
    if (value == "cmn") return "zh";
    const auto code = QLocale::languageToCode(QLocale::codeToLanguage(value));
    return codes().contains(code) ? code : QString();
}

inline QString name(const QString &code) {
    if (code == "jw") return "Javanese";
    if (code == "no") return "Norwegian";
    if (code == "tl") return "Tagalog";
    const auto language = QLocale::codeToLanguage(code);
    return language == QLocale::AnyLanguage || language == QLocale::C ? code : QLocale::languageToString(language);
}

inline QList<int> positions(int seconds) {
    if (seconds <= 30) return {0};
    if (seconds <= 90) return {0, seconds - 30};
    if (seconds < 810) return {seconds / 4, seconds / 2, std::min(seconds - 30, 3 * seconds / 4)};
    // A theme or recap can be in another language. Sample actual scenes.
    return {300, 720, std::max(765, 4 * seconds / 5)};
}

struct Sample { QString code; float confidence; };
struct Decision { QString likely; bool certain; };

// Scenes can be in different languages, so samples that disagree still name the likeliest one.
inline Decision decide(const QList<Sample> &samples) {
    const Sample *best = nullptr;
    int most = 0;
    for (const auto &s : samples) {
        const int votes = int(std::count_if(samples.begin(), samples.end(), [&](const Sample &other) {
            return other.code == s.code && other.confidence >= .6f;
        }));
        if (best && (votes < most || (votes == most && s.confidence <= best->confidence))) continue;
        best = &s;
        most = votes;
    }
    if (!best) return {{}, false};
    return {best->code, samples.size() == 1 ? best->confidence >= .8f : most > 0};
}
}
