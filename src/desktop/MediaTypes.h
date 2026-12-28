#pragma once

#include <QCollator>
#include <QStringList>
#include <algorithm>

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

// By name as people count, so episode 2 comes before episode 10.
inline void sortNaturally(QStringList &names) {
    QCollator order(QLocale().language() == QLocale::C ? QLocale(QLocale::English) : QLocale());
    order.setNumericMode(true);
    order.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(names.begin(), names.end(), [&](const QString &a, const QString &b) {
        const int cmp = order.compare(a, b);
        return cmp ? cmp < 0 : a < b;
    });
}
