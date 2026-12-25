#pragma once
#include <QStringList>
#include <functional>

namespace TranslationEngine {
using Generate = std::function<QString(const QString &prompt, int limit)>;
using Progress = std::function<void(int percent)>;

// How to ask one particular model. In each, %1 is the source language and a
// space, or nothing, %2 the target language and %3 the text.
struct Prompts { QString lines, line, retry; };

struct Result {
    QList<QStringList> cues;
    int retained = 0;
};

// Each inner list is a single timed cue, possibly with multiple dialogue turns.
// Only text and identifiers cross the inference boundary.
Result translate(const QList<QStringList> &source, const QString &from, const QString &to,
                 const Prompts &prompts, const Generate &generate, const Progress &progress);
}
