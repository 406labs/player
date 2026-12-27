#pragma once

#include <QList>
#include <QString>

struct AudioStream {
    int index;
    QString codec;
    // Whether FFmpeg can start a decoder for it, which mpv needs too.
    bool starts;
};

// The file's audio streams in order. Empty when FFmpeg can't open the file.
QList<AudioStream> audioStreams(const QString &path);
