#pragma once
#include "LanguageModel.h"
#include <functional>

// Tells which language subtitles are written in. Two detectors have to agree, and there has to
// be enough text: a wrong language is worse than asking for it.
class LanguageDetector final {
public:
    // How likely each language is for a line, in the order of the codes.
    using Rate = std::function<std::vector<float>(const QString &line)>;
    // The language of a longer text, or nothing if it isn't clear.
    using Name = std::function<QString(const QString &text)>;
    LanguageDetector() = default;
    LanguageDetector(QStringList codes, Rate rate, Name name);
    ~LanguageDetector();
    Q_DISABLE_COPY_MOVE(LanguageDetector)

    // Reads the downloaded files. Only one detector can have them at a time.
    bool load(const QByteArray &model, const QByteArray &tables);
    bool ready() const { return rate && name; }
    // The ones it can tell apart.
    const QStringList &languages() const { return codes; }
    // The language that most of these subtitles are in, or nothing when Player can't be sure.
    QString detect(const QStringList &cues) const;
    // The language of each one. A film can switch between several, but a short or doubtful scene
    // counts as the film's main language. Empty where the detectors don't agree.
    QStringList each(const QStringList &cues) const;
private:
    LanguageModel model;
    QByteArray tables;
    QStringList codes;
    Rate rate;
    Name name;
};
