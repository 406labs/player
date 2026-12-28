#include "LanguageModel.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

namespace {
constexpr int choices = 256; // What one byte can pick from.

// The numbers in the file are little-endian, like every computer Player runs on.
struct Reader {
    const QByteArray &file;
    qsizetype at = 0;
    bool good = true;
    bool has(qint64 bytes) { return good = good && bytes >= 0 && bytes <= file.size() - at; }
    template<typename Number> Number number() {
        Number value{};
        if (has(sizeof value)) { std::memcpy(&value, file.constData() + at, sizeof value); at += sizeof value; }
        return value;
    }
    QByteArray bytes(qint64 count) {
        if (!has(count)) return {};
        return file.mid(std::exchange(at, at + count), count);
    }
    QByteArray text() {
        const auto end = file.indexOf('\0', at);
        if (end < 0) { good = false; return {}; }
        const auto value = bytes(end - at);
        ++at;
        return value;
    }
    std::vector<float> floats(qint64 count) {
        std::vector<float> values;
        if (!has(count) || !has(count * qint64(sizeof(float)))) { good = false; return values; }
        values.resize(size_t(count));
        std::memcpy(values.data(), file.constData() + at, values.size() * sizeof(float));
        at += count * qint64(sizeof(float));
        return values;
    }
};

// fastText's own, which treats each byte as signed.
unsigned hash(const QByteArray &text) {
    unsigned value = 2166136261u;
    for (const char byte : text) value = (value ^ unsigned(int(static_cast<signed char>(byte)))) * 16777619u;
    return value;
}

const QByteArray lineEnd = "</s>";
}

void LanguageModel::Pieces::add(std::vector<float> &sum, const uchar *code, float weight) const {
    for (int part = 0; part < parts; ++part) {
        const int length = part == parts - 1 ? last : size;
        const auto *piece = values.data() + (part == parts - 1 ? part * choices * size + code[part] * last : (part * choices + code[part]) * size);
        for (int i = 0; i < length; ++i) sum[size_t(part * size + i)] += weight * piece[i];
    }
}

bool LanguageModel::load(const QByteArray &file) {
    *this = {};
    LanguageModel next;
    Reader in{file};
    const auto kind = in.number<qint32>(), version = in.number<qint32>(), width = in.number<qint32>();
    in.bytes(4 * 4);
    const auto wordRuns = in.number<qint32>(), loss = in.number<qint32>(), task = in.number<qint32>(), buckets = in.number<qint32>();
    next.shortest = in.number<qint32>();
    next.longest = in.number<qint32>();
    in.bytes(4 + 8);
    // A classifier with one answer for each line, made of words and pieces of words.
    if (!in.good || kind != 793712314 || version != 12 || wordRuns > 1 || loss != 3 || task != 3 || width < 1 || width > 1024 ||
        buckets < 1 || next.shortest < 1 || next.longest < next.shortest || next.longest > 16) return false;
    next.buckets = unsigned(buckets);
    const auto entries = in.number<qint32>();
    next.wordCount = in.number<qint32>();
    const auto labels = in.number<qint32>();
    in.bytes(8);
    const auto kept = in.number<qint64>();
    if (!in.good || next.wordCount < 0 || labels < 2 || labels > 1000 || entries != next.wordCount + labels || kept < 0) return false;
    for (int i = 0; i < entries && in.good; ++i) {
        const auto text = in.text();
        in.bytes(8);
        const auto label = in.number<qint8>();
        if (label != (i >= next.wordCount)) return false;
        if (!label) next.words.insert(text, i);
        else if (text.startsWith("__label__")) next.codes << QString::fromUtf8(text.mid(9));
        else return false;
    }
    for (qint64 i = 0; i < kept && in.good; ++i) {
        const auto gram = in.number<qint32>();
        next.grams.insert(gram, in.number<qint32>());
    }
    const auto pieces = [&](int wanted) {
        Pieces result;
        result.width = in.number<qint32>();
        result.parts = in.number<qint32>();
        result.size = in.number<qint32>();
        result.last = in.number<qint32>();
        if (result.width != wanted || result.parts < 1 || result.size < 1 || result.last < 1 || result.last > result.size ||
            (result.parts - 1) * qint64(result.size) + result.last != wanted) in.good = false;
        else result.values = in.floats(qint64(wanted) * choices);
        return result;
    };
    const bool compressed = in.number<quint8>(), scaled = in.number<quint8>();
    const auto rowCount = in.number<qint64>(), rowWidth = in.number<qint64>();
    const auto size = in.number<qint32>();
    next.rows = in.bytes(size);
    next.pieces = pieces(width);
    if (!in.good || !compressed || !scaled || rowWidth != width || rowCount != next.wordCount + kept || size != rowCount * next.pieces.parts) return false;
    next.scales = in.bytes(rowCount);
    next.lengths = pieces(1);
    const bool compressedOutput = in.number<quint8>();
    const auto outputRows = in.number<qint64>(), outputWidth = in.number<qint64>();
    if (!in.good || compressedOutput || outputRows != labels || outputWidth != width) return false;
    next.output = in.floats(qint64(labels) * width);
    if (!in.good || in.at != file.size() ||
        std::any_of(next.grams.cbegin(), next.grams.cend(), [&](int row) { return row < 0 || row >= kept; })) return false;
    *this = std::move(next);
    return true;
}

void LanguageModel::add(std::vector<int> &found, const QByteArray &word) const {
    if (const auto known = words.constFind(word); known != words.cend()) found.push_back(*known);
    if (word == lineEnd) return;
    const QByteArray text = '<' + word + '>';
    const auto inside = [&](qsizetype i) { return i < text.size() && (uchar(text[i]) & 0xc0) == 0x80; };
    for (qsizetype start = 0; start < text.size(); ++start) {
        if (inside(start)) continue;
        qsizetype end = start;
        for (int length = 1; length <= longest && end < text.size(); ++length) {
            do ++end; while (inside(end));
            // A lone edge of a word says nothing.
            if (length < shortest || (length == 1 && (start == 0 || end == text.size()))) continue;
            const auto row = grams.constFind(int(hash(text.mid(start, end - start)) % buckets));
            if (row != grams.cend()) found.push_back(wordCount + *row);
        }
    }
}

std::vector<float> LanguageModel::rate(const QString &line) const {
    std::vector<int> found;
    if (empty()) return {};
    const auto parts = line.toLower().simplified().split(' ', Qt::SkipEmptyParts);
    for (const auto &part : parts) add(found, part.toUtf8());
    add(found, lineEnd);
    if (found.empty()) return {};
    const auto width = size_t(pieces.width);
    std::vector<float> sum(width), result(size_t(codes.size()));
    const auto *row = reinterpret_cast<const uchar *>(rows.constData()), *scale = reinterpret_cast<const uchar *>(scales.constData());
    for (const int id : found) pieces.add(sum, row + qsizetype(id) * pieces.parts, lengths.values[scale[id]]);
    for (size_t code = 0; code < result.size(); ++code) {
        for (size_t i = 0; i < width; ++i) result[code] += sum[i] / float(found.size()) * output[code * width + i];
    }
    const float top = *std::max_element(result.cbegin(), result.cend());
    float total = 0;
    for (auto &value : result) total += value = std::exp(value - top);
    for (auto &value : result) value /= total;
    return result;
}
