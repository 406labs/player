#pragma once
#include "SegmentPicture.h"
#include "SegmentRules.h"
#include <QFileInfo>
#include <QHash>

namespace EpisodeAudio {
QString normalized(QString tag);
QString soundOf(const QList<Part> &parts);
struct Recording {
    QString path;
    qint64 size = 0, modified = 0;
    Track track;
    double duration = 0;
    Episode episode;
    QString hash;
    QString original; // Another recording with the same sound, when it's a copy.
    double start = 0; // Its first timestamp. Only decoding needs it, so it isn't saved.
    const QString &sound() const { return original.isEmpty() ? hash : original; }
    bool sameFile(const Recording &other) const;
    static Recording fromFile(const QString &name, Track track, double duration);
};

// The fingerprints of one recording.
struct Print {
    Recording source;
    QList<Part> parts;
    bool complete = true;  // False for what an earlier version saved, which covers only some of the file.
    QStringList compared;  // The sounds it was compared with.
};

// Where a theme is in a recording.
struct Place {
    Span span;
    double bits = 0;     // From the theme's own words.
    bool strong = true;
    Span exact;          // After looking at the picture. Empty before that.
    bool compared = false; // Whether that included the picture of other episodes, or none of them could help.
    int rules = 0;       // The edgeRules it was compared with.
};
struct Member {
    Recording source;
    QList<Place> places;
};
// Something that at least two episodes share. The first member is the one its words come from.
struct Theme {
    QString file;
    Part part; // The segment with some sound around it.
    Span interval;
    QList<Member> members;
    struct Without { QString sound; Episode episode; };
    QList<Without> without; // Episodes that don't have it. The others weren't checked.
    double duration() const { return members.first().source.duration; }
    const Member *member(const Recording &recording) const;
    bool checked(const Recording &recording) const;
};

// What is saved about one show.
class Library {
public:
    Library(const QString &root, const Episode &episode);
    QList<Theme> themes;
    QList<Print> prints; // The nearest episodes first.
    // The saved fingerprints of this file, for any of its tracks.
    QList<Print> saved(const Recording &file) const;
    void add(const Print &print);
    void save(const Print &print) const;
    void save(Theme &theme) const;
    // The picture around the segments of this file.
    QList<View> views(const Recording &file) const;
    void save(const Recording &file, View view);
    // Whether it counts as evidence for a segment at this time. It doesn't after its segment was
    // dismissed, or when another file has taken its place.
    bool usable(const Recording &recording, double time) const;
private:
    QString root, prefix;
    Episode episode;
    mutable QHash<QString,int> dismissed; // -1 for a replaced file.
    mutable QHash<QString,QList<View>> seen; // By path.
};
}
