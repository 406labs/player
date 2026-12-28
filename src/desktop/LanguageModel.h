#pragma once
#include <QHash>
#include <QStringList>
#include <vector>

// Rates how likely a line of text is in each language. It reads a compressed fastText
// classifier, https://fasttext.cc, and does only what that needs.
class LanguageModel final {
public:
    // Leaves the model empty if the file isn't one it can use.
    bool load(const QByteArray &file);
    bool empty() const { return codes.isEmpty(); }
    const QStringList &languages() const { return codes; }
    // One share for each of languages(), adding up to 1. Empty if the line has nothing to go by.
    std::vector<float> rate(const QString &line) const;
private:
    // A vector is stored as a few numbers that each pick a piece from a shared list.
    struct Pieces {
        int width = 0, size = 0, last = 0, parts = 0;
        std::vector<float> values;
        void add(std::vector<float> &sum, const uchar *code, float weight) const;
    };
    QStringList codes;
    QHash<QByteArray, int> words;
    QHash<int, int> grams;
    int wordCount = 0, shortest = 0, longest = 0;
    unsigned buckets = 0;
    Pieces pieces, lengths;
    QByteArray rows, scales;
    std::vector<float> output;
    void add(std::vector<int> &found, const QByteArray &word) const;
};
