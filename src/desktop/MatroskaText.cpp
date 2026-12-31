#include "MatroskaText.h"
#include <QHash>
#include <QSet>
#include <QtEndian>
#include <algorithm>
#include <tuple>

namespace MatroskaText {
namespace {
// What a real file stays far below.
constexpr qint64 largestIndex = 32 << 20, largestTracks = 16 << 20, largestList = 1 << 20, largestLine = 64 << 10;
constexpr qint64 mostText = 32 << 20, mostUnpacked = 64 << 20;
constexpr int mostTracks = 1000, mostLines = 200000, mostElements = 100;
// Going to another place can take a hard disk as long as reading this much. The same goes for a place that is this near.
constexpr qint64 jump = 256 << 10;
constexpr double longest = 360000;

enum Id : quint32 {
    Head = 0x1A45DFA3, Segment = 0x18538067, SeekHead = 0x114D9B74, Seek = 0x4DBB, SeekId = 0x53AB, SeekPosition = 0x53AC,
    Info = 0x1549A966, TimestampScale = 0x2AD7B1, Tracks = 0x1654AE6B, TrackEntry = 0xAE, TrackNumber = 0xD7, TrackType = 0x83,
    CodecId = 0x86, Name = 0x536E, Language = 0x22B59C, LanguageTag = 0x22B59D, ContentEncodings = 0x6D80, ContentEncoding = 0x6240,
    EncodingScope = 0x5032, EncodingType = 0x5033, Compression = 0x5034, CompressionKind = 0x4254, CompressionSettings = 0x4255,
    Index = 0x1C53BB6B, CuePoint = 0xBB, CueTime = 0xB3, CuePositions = 0xB7, CueTrack = 0xF7, CueCluster = 0xF1,
    CueRelative = 0xF0, CueDuration = 0xB2, Cluster = 0x1F43B675, BlockGroup = 0xA0, Block = 0xA1, BlockDuration = 0x9B,
    SimpleBlock = 0xA3,
};

// A number that says itself how long it is. Without its marker, one with every bit set means the size isn't known.
struct Number {
    quint64 value = 0;
    int length = 0;
    bool unknown = false;
};
Number number(QByteArrayView data, int longestAllowed, bool keepMarker) {
    if (data.isEmpty()) return {};
    const auto first = quint8(data[0]);
    int length = 1;
    while (length <= 8 && !(first & (0x80 >> (length - 1)))) ++length;
    if (length > longestAllowed || length > data.size()) return {};
    quint64 value = keepMarker ? first : first & (0xFF >> length);
    for (int i = 1; i < length; ++i) value = value << 8 | quint8(data[i]);
    return {value, length, !keepMarker && value == (quint64(1) << 7 * length) - 1};
}

struct Element {
    quint32 id = 0;
    // The bytes before its content, and the content's size. Without a known size, that's -1.
    int header = 0;
    qint64 size = 0;
};
Element element(QByteArrayView data) {
    const auto id = number(data, 4, true);
    if (!id.length) return {};
    const auto size = number(data.sliced(id.length), 8, false);
    if (!size.length || (!size.unknown && size.value > quint64(1) << 60)) return {};
    return {quint32(id.value), id.length + size.length, size.unknown ? -1 : qint64(size.value)};
}

// Calls back with each element inside. False if they don't fit their parent.
template<typename Each>
bool each(QByteArrayView data, Each callback) {
    while (!data.isEmpty()) {
        const auto next = element(data);
        if (!next.id || next.size < 0 || next.size > data.size() - next.header) return false;
        if (!callback(next.id, data.sliced(next.header, next.size))) return false;
        data = data.sliced(next.header + next.size);
    }
    return true;
}

quint64 integer(QByteArrayView data) {
    quint64 value = 0;
    if (data.size() <= 8) for (const char byte : data) value = value << 8 | quint8(byte);
    return value;
}
QString string(QByteArrayView data) {
    const auto end = data.indexOf('\0');
    return QString::fromUtf8(end < 0 ? data : data.first(end)).left(200);
}

struct Entry {
    Track track;
    quint64 number = 0, type = 0;
    // What each line lacks at its beginning, or whether it's packed.
    QByteArray prefix;
    bool packed = false, readable = true;
};
struct Place {
    int entry = 0;
    qint64 cluster = 0, relative = 0;
    quint64 time = 0, duration = 0;
};

class Reader {
public:
    Reader(QIODevice &file, const std::function<bool(double)> &stopped) : file(file), stopped(stopped), size(file.size()) {}

    std::optional<QList<Track>> read() {
        const auto head = elementAt(0);
        if (head.id != Head || head.size < 0 || head.size > largestList) return {};
        const auto segment = elementAt(head.header + head.size);
        if (segment.id != Segment) return {};
        base = head.header + head.size + segment.header;
        if (!findParts() || !tracks || !readTracks(content(tracks, Tracks, largestTracks))) return {};
        if (std::none_of(entries.cbegin(), entries.cend(), [](const Entry &entry) { return !entry.track.codec.isEmpty(); }))
            return QList<Track>{};
        if (!index) return {};
        if (info) {
            const auto data = content(info, Info, largestList);
            if (data.isEmpty() || !each(data, [&](quint32 id, QByteArrayView value) { if (id == TimestampScale) scale = integer(value); return true; }) ||
                !scale || scale > 1000000000) return {};
        }
        if (!readIndex(content(index, Index, largestIndex)) || !readLines()) return {};
        QList<Track> found;
        for (auto &entry : entries) {
            if (entry.track.codec.isEmpty()) continue;
            std::stable_sort(entry.track.cues.begin(), entry.track.cues.end(), [](const Cue &a, const Cue &b) { return a.start < b.start; });
            found.append(std::move(entry.track));
        }
        return found;
    }

private:
    QIODevice &file;
    const std::function<bool(double)> &stopped;
    const qint64 size;
    qint64 base = 0, info = 0, tracks = 0, index = 0;
    double part = 0;
    quint64 scale = 1000000;
    // When the picture starts, which is where playback starts to count.
    std::optional<quint64> first;
    QList<Entry> entries;
    QList<Place> places;
    qint64 unpacked = 0;

    QByteArray bytes(qint64 at, qint64 count) {
        if (at < 0 || at >= size || count <= 0 || stopped(part) || !file.seek(at)) return {};
        return file.read(std::min(count, size - at));
    }
    Element elementAt(qint64 at) { return element(bytes(at, 12)); }
    // All of an element's content, or nothing.
    QByteArray content(qint64 at, quint32 id, qint64 most) {
        const auto found = elementAt(at);
        if (found.id != id || found.size <= 0 || found.size > most) return {};
        const auto data = bytes(at + found.header, found.size);
        return data.size() == found.size ? data : QByteArray();
    }

    void remember(quint32 id, qint64 at) {
        if (id == Info && !info) info = at;
        if (id == Tracks && !tracks) tracks = at;
        if (id == Index && !index) index = at;
    }
    // The parts at the beginning say where the others are.
    bool findParts() {
        QList<qint64> lists;
        QSet<qint64> seen;
        const auto readList = [&](qint64 at) {
            if (seen.contains(at) || seen.size() >= 8) return true;
            seen.insert(at);
            return each(content(at, SeekHead, largestList), [&](quint32 id, QByteArrayView seek) {
                if (id != Seek) return true;
                quint32 what = 0;
                quint64 where = 0;
                if (!each(seek, [&](quint32 id, QByteArrayView value) {
                    if (id == SeekId) what = quint32(integer(value));
                    if (id == SeekPosition) where = integer(value);
                    return true;
                })) return false;
                if (where >= quint64(size)) return true;
                if (what == SeekHead) lists.append(base + qint64(where));
                else remember(what, base + qint64(where));
                return true;
            });
        };
        qint64 at = base;
        for (int i = 0; i < mostElements && at < size; ++i) {
            const auto next = elementAt(at);
            if (!next.id || next.id == Cluster) break;
            if (next.id == SeekHead && !readList(at)) return false;
            remember(next.id, at);
            if (next.size < 0 || (info && tracks && index)) break;
            at += next.header + next.size;
        }
        while (!lists.isEmpty() && !(info && tracks && index)) if (!readList(lists.takeFirst())) return false;
        return true;
    }

    bool readTracks(const QByteArray &data) {
        int stream = 0;
        return !data.isEmpty() && each(data, [&](quint32 id, QByteArrayView value) {
            if (id != TrackEntry) return true;
            Entry entry;
            QString codec, tag;
            entry.track.language = "eng";
            const auto field = [&](quint32 id, QByteArrayView value) {
                if (id == TrackNumber) entry.number = integer(value);
                if (id == TrackType) entry.type = integer(value);
                if (id == CodecId) codec = string(value);
                if (id == Name) entry.track.title = string(value);
                if (id == Language) entry.track.language = string(value);
                if (id == LanguageTag) tag = string(value);
                return id != ContentEncodings || readEncodings(value, entry);
            };
            if (!each(value, field)) return false;
            // FFmpeg skips the others, so they have no number there.
            if (codec.isEmpty() || (entry.type != 1 && entry.type != 2 && entry.type != 17 && entry.type != 33)) return true;
            entry.track.stream = stream++;
            if (!tag.isEmpty()) entry.track.language = tag;
            if (entry.type == 17) {
                if (codec == "S_TEXT/UTF8" || codec == "S_TEXT/ASCII") entry.track.codec = "subrip";
                else if (codec == "S_TEXT/WEBVTT") entry.track.codec = "webvtt";
                else if (codec == "S_TEXT/ASS" || codec == "S_TEXT/SSA" || codec == "S_ASS" || codec == "S_SSA") entry.track.codec = "ass";
                // Another kind of text. FFmpeg may know it.
                else if (codec.startsWith("S_TEXT/") && codec != "S_TEXT/USF") return false;
                if (!entry.track.codec.isEmpty() && !entry.readable) return false;
            }
            entries.append(entry);
            return entries.size() <= mostTracks;
        });
    }
    static bool readEncodings(QByteArrayView data, Entry &entry) {
        int count = 0;
        return each(data, [&](quint32 id, QByteArrayView value) {
            if (id != ContentEncoding) return true;
            quint64 scope = 1, type = 0, kind = 0;
            QByteArray settings;
            if (!each(value, [&](quint32 id, QByteArrayView value) {
                if (id == EncodingScope) scope = integer(value);
                if (id == EncodingType) type = integer(value);
                return id != Compression || each(value, [&](quint32 id, QByteArrayView value) {
                    if (id == CompressionKind) kind = integer(value);
                    if (id == CompressionSettings) settings = value.toByteArray();
                    return true;
                });
            })) return false;
            if (++count > 1 || type || (kind != 0 && kind != 3) || settings.size() > largestLine) entry.readable = false;
            else if (scope & 1) {
                entry.packed = kind == 0;
                if (kind == 3) entry.prefix = settings;
            }
            return true;
        });
    }

    bool readIndex(const QByteArray &data) {
        QHash<quint64, int> numbers;
        for (int i = 0; i < entries.size(); ++i) numbers.insert(entries.at(i).number, i);
        QSet<int> found;
        if (data.isEmpty() || !each(data, [&](quint32 id, QByteArrayView point) {
            if (id != CuePoint) return true;
            quint64 time = 0;
            QList<Place> here;
            if (!each(point, [&](quint32 id, QByteArrayView value) {
                if (id == CueTime) time = integer(value);
                if (id != CuePositions) return true;
                quint64 track = 0, cluster = 0, duration = 0;
                std::optional<quint64> relative;
                if (!each(value, [&](quint32 id, QByteArrayView value) {
                    if (id == CueTrack) track = integer(value);
                    if (id == CueCluster) cluster = integer(value);
                    if (id == CueRelative) relative = integer(value);
                    if (id == CueDuration) duration = integer(value);
                    return true;
                })) return false;
                const auto entry = numbers.constFind(track);
                if (entry == numbers.cend()) return true;
                if (entries.at(*entry).track.codec.isEmpty()) {
                    here.append({-1, 0, 0, 0, 0});
                    return true;
                }
                // Without its place inside the cluster, all of that would have to be read.
                if (!relative || cluster >= quint64(size) || *relative >= quint64(size)) return false;
                here.append({*entry, qint64(cluster), qint64(*relative), 0, duration});
                return true;
            })) return false;
            for (auto &place : here) {
                place.time = time;
                if (place.entry < 0) first = std::min(first.value_or(time), time);
                else {
                    found.insert(place.entry);
                    places.append(place);
                }
            }
            return places.size() <= mostLines;
        })) return false;
        for (int i = 0; i < entries.size(); ++i)
            if (!entries.at(i).track.codec.isEmpty() && !found.contains(i)) return false;
        // In the order they're stored, so a hard disk goes over them once.
        std::sort(places.begin(), places.end(), [](const Place &a, const Place &b) {
            return std::tie(a.cluster, a.relative, a.entry) < std::tie(b.cluster, b.relative, b.entry);
        });
        const auto last = std::unique(places.begin(), places.end(), [](const Place &a, const Place &b) {
            return a.cluster == b.cluster && a.relative == b.relative && a.entry == b.entry;
        });
        places.erase(last, places.end());
        qint64 jumps = 0, end = -jump;
        for (const auto &place : std::as_const(places)) {
            const auto at = place.cluster + place.relative;
            if (at - end >= jump) ++jumps;
            end = at;
        }
        return jumps <= 1 + size / jump;
    }

    // One line without its packing, and the block's own duration if it has one.
    struct Line {
        QByteArray text;
        quint64 duration = 0;
    };
    // Nothing if there's no line of this track.
    std::optional<Line> lineAt(qint64 at, const Place &place) {
        auto data = bytes(at, 1024);
        const auto group = element(data);
        if ((group.id != BlockGroup && group.id != SimpleBlock) || group.size < 0 || group.size > largestLine) return {};
        const auto whole = group.header + group.size;
        if (data.size() < whole) data += bytes(at + data.size(), whole - data.size());
        if (data.size() < whole) return {};
        const auto body = QByteArrayView(data).sliced(group.header, group.size);
        QByteArrayView block = group.id == SimpleBlock ? body : QByteArrayView();
        Line line{{}, place.duration};
        if (group.id == BlockGroup && !each(body, [&](quint32 id, QByteArrayView value) {
            if (id == Block) block = value;
            if (id == BlockDuration) line.duration = integer(value);
            return true;
        })) return {};
        const auto track = number(block, 8, false);
        // Its time within the cluster and its flags come before the text. Several lines in one block aren't usual for text.
        if (!track.length || track.value != entries.at(place.entry).number || block.size() < track.length + 3 || block[track.length + 2] & 0x06) return {};
        line.text = block.sliced(track.length + 3).toByteArray();
        return line;
    }

    bool readLines() {
        const double unit = scale / 1e9, start = first.value_or(0) * unit;
        qint64 cluster = -1, head = 0, total = 0;
        bool sure = false;
        for (qsizetype i = 0; i < places.size(); ++i) {
            const auto &place = std::as_const(places).at(i);
            part = double(i) / places.size();
            if (place.cluster != cluster) sure = false;
            cluster = place.cluster;
            // The heads of clusters are nearly always equally long. Reading each would double the way for a hard disk.
            auto line = head ? lineAt(base + cluster + head + place.relative, place) : std::nullopt;
            if (!line && !sure) {
                const auto found = elementAt(base + cluster);
                if (found.id != Cluster) return false;
                head = found.header;
                sure = true;
                line = lineAt(base + cluster + head + place.relative, place);
            }
            if (!line) return false;
            auto &entry = entries[place.entry];
            if (entry.packed && !unpack(line->text)) return false;
            line->text.prepend(entry.prefix);
            total += line->text.size();
            if (total > mostText) return false;
            // Players show a line without an end until the next one.
            const double from = place.time * unit - start, length = line->duration ? line->duration * unit : 4;
            if (from < -60 || from > longest || length > longest) continue;
            entry.track.cues.append({std::max(0., from), std::max(0., from) + length, line->text});
        }
        return true;
    }
    // A little can unpack to very much.
    bool unpack(QByteArray &text) {
        QByteArray packed(4, 0);
        qToBigEndian(quint32(std::min<qint64>(largestLine, text.size() * 4)), packed.data());
        text = qUncompress(packed + text);
        unpacked += text.size();
        return !text.isEmpty() && text.size() <= largestLine && unpacked <= mostUnpacked;
    }
};
}

std::optional<QList<Track>> read(QIODevice &file, const std::function<bool(double)> &stopped) {
    if (file.isSequential() || file.size() <= 0) return {};
    return Reader(file, stopped).read();
}
}
