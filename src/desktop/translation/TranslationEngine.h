#pragma once
#include <QStringList>
#include <functional>

namespace TranslationEngine {
using Generate = std::function<QString(const QString &prompt, int limit)>;
using Progress = std::function<void(int percent)>;

struct Result {
    QList<QStringList> cues;
    int retained = 0;
};

// Each inner list is a single timed cue, possibly with multiple dialogue turns.
// Only text and identifiers cross the inference boundary.
Result translate(const QList<QStringList> &source, const QString &from, const QString &to,
                 const Generate &generate, const Progress &progress);
}
