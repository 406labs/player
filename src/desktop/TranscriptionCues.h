#pragma once
#include <QList>
#include <QString>
#include <functional>

namespace TranscriptionCues {
// All times in milliseconds on the original media timeline. A token can
// contain part of a UTF-8 character. Preserve bytes until the full line is known.
struct Token {
    QByteArray bytes;
    int time;
    float probability = 1;
};
struct Segment {
    int start, end;
    QString text;
    QList<Token> tokens;
};
using Segments = QList<Segment>;
enum class Speech { Absent, Present, Unknown };
struct Enhanced {
    Segments lines;
    bool warning = false;
    int added = 0, removed = 0;
};
QList<int> beams(const QByteArray &language, bool enhanced);
Enhanced enhance(const Segments &primary, const Segments &alternate,
                 const std::function<Speech(int, int)> &speech);
Segments layout(const Segments &lines, int duration);
QByteArray render(const Segments &lines);
constexpr int maxBytes = 5'000'000;
bool valid(const QByteArray &srt, int duration);
}
