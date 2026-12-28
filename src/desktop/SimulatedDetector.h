#pragma once
// Stands in for the language detector in tests. The first word of a line is its language.
#include "LanguageDetector.h"
#include <algorithm>

namespace {
const QStringList &testLanguages() {
    static const QStringList codes{"en", "es", "ja", "sr"};
    return codes;
}

const LanguageDetector *testDetector() {
    static const LanguageDetector detector(testLanguages(), [](const QString &line) {
        std::vector<float> shares(size_t(testLanguages().size()), .02f);
        const auto index = testLanguages().indexOf(line.section(' ', 0, 0));
        if (index < 0) return std::vector<float>{};
        shares[size_t(index)] = .94f;
        return shares;
    }, [](const QString &text) {
        const auto words = text.split(' ');
        return *std::max_element(testLanguages().cbegin(), testLanguages().cend(), [&](const QString &a, const QString &b) {
            return words.count(a) < words.count(b);
        });
    });
    return &detector;
}

// Subtitles with one line in each of these languages, as "en 1 and some more words for it".
QByteArray testSubtitles(const QStringList &languages) {
    QByteArray srt;
    for (qsizetype i = 0; i < languages.size(); ++i)
        srt += QString("%1\n00:00:0%2,100 --> 00:00:0%2,900\n%3 %1 and some more words for it\n\n")
                   .arg(i + 1).arg(i / 5).arg(languages[i]).toUtf8();
    return srt;
}
}
