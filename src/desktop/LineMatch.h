#pragma once
#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

// Finds subtitles by words someone remembers, in the open video and in other episodes.
namespace LineMatch {
// The words as they're shown, without markup.
QString plain(QString text);
// Without case, accents and punctuation.
QString folded(const QString &text);

struct Line {
    double start = 0, end = 0;
    QString text, folded;
    // Its sentence goes on in the next subtitle.
    bool open = false;
};
Line line(double start, double end, const QString &text);

// What is needed to look for words. The text belongs to someone else.
struct View {
    double start = 0, end = 0;
    QStringView folded;
    bool open = false;
};

// All lines of a track, close together. On their own, they'd take three times the memory, and there can be hundreds of episodes.
class Lines {
public:
    Lines() = default;
    explicit Lines(const QList<Line> &lines);
    qsizetype size() const { return places.size(); }
    bool isEmpty() const { return places.isEmpty(); }
    Line at(qsizetype index) const;
    QList<View> views() const;
private:
    struct Place {
        // In milliseconds, and where its words end.
        qint32 start = 0, end = 0;
        quint32 text = 0, folded = 0;
        bool open = false;
    };
    QList<Place> places;
    QByteArray text;
    QString folded;
};

struct Match {
    // The first line, and whether the sentence it's in ends in the one after it.
    qsizetype line = 0;
    bool joined = false;
    // Some word was found with a typo in it.
    bool approximate = false;
};

// Every word has to be there, in any order.
class Query {
public:
    explicit Query(const QString &text);
    bool isEmpty() const { return words.isEmpty(); }
    bool operator==(const Query &other) const { return words == other.words; }
    // The lines are in the order they're shown. So are the matches. It takes a third of the time without typos.
    QList<Match> find(const QList<View> &lines, bool typos = true) const;
    // The text as HTML, with the words that were found in bold.
    QString marked(const QString &text) const;
private:
    enum class Fit { None, Approximate, Exact };
    static Fit fit(const QString &word, QStringView line, bool typos);
    QStringList words;
};
}
