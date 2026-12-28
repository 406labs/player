#pragma once
#include "FingerprintMatch.h"
#include <QFileInfo>

namespace EpisodeAudio {
QString normalized(QString tag);
struct Recording {
    QString path;
    qint64 size = 0, modified = 0;
    Track track;
    double duration = 0;
    QString hash;
    Span interval, visual;
    double start = 0; // Its first timestamp. Only decoding needs it, so it isn't saved.
    bool sameFile(const Recording &other) const;
    bool valid(Span span, bool ending) const;
    bool usable(bool ending) const;
    static Recording fromFile(const QString &name, Track track, double duration);
};

struct Window {
    Recording source;
    Words words;
    double offset = 0;
    double end() const { return source.duration-offset; }
};
struct Theme {
    QString file;
    Words words;
    double offset = 0;
    int required = 0;
    QList<Recording> members;
    bool extends(const Theme &shorter) const;
    // within also finds the theme when the file shares more than that with its first member.
    Span match(const Window &current, bool ending, bool within = false) const;
};

class Library {
public:
    Library(const QString &root, bool ending);
    QList<Theme> themes;
    QStringList observations() const;
    Window read(const QString &file) const;
    Window cached(const Recording &recording) const;
    void remember(const Window &window) const;
    void save(Theme &theme, const QList<Recording> &members) const;
    static void touch(const QString &file);
private:
    QString filename(const Recording &recording) const;
    QString root, prefix;
    bool ending;
};
}
