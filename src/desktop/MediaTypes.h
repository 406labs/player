#pragma once

#include <QStringList>

inline const QStringList &audioSuffixes() {
    static const auto types = QStringLiteral("mp3 m4a aac flac wav aiff ogg opus").split(' ');
    return types;
}

// File suffixes Player lists in folders and offers to open from the desktop shell.
inline const QStringList &mediaSuffixes() {
    static const auto types = QStringLiteral(
        "mkv mp4 m4v mov avi webm mpg mpeg ts m2ts wmv flv ogv").split(' ') + audioSuffixes();
    return types;
}
