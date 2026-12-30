#pragma once
#include "PlaybackStore.h"
#include "Volumes.h"
#include <QMap>
#include <functional>

// Everything Player asks a drive about a media file before it opens it. What follows uses these answers,
// because the window's thread can't wait for more of them.
struct MediaFile {
    // Where the file really is, or empty when Player can't open it.
    QString path;
    qint64 size = 0, modified = 0;
    Volume volume;
    PlaybackRecord record;
    // How loud its audio streams are, if that has been measured.
    QMap<int, double> levels;

    // Waits for the drive, so it's for another thread.
    static MediaFile read(const QString &path, const std::function<Volume(const QString &folder)> &volumeAt);
};
