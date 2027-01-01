#pragma once
#include "Loudness.h"
#include "PlaybackStore.h"
#include "Volumes.h"
#include <functional>

// Everything Player asks a drive about a media file before it opens it. What follows uses these answers,
// because the window's thread can't wait for more of them.
struct MediaFile {
    // Where the file really is, or empty when Player can't open it. Everything saved about it goes by this.
    QString path;
    // The name it was opened by, in the folder that lists it. Another one than path if that name is a link to the file.
    QString listed;
    qint64 size = 0, modified = 0;
    Volume volume;
    PlaybackRecord record;
    // What its loudness is stored under.
    std::optional<LoudnessScan::Snapshot> snapshot;

    // Waits for the drive, so it's for another thread.
    static MediaFile read(const QString &path, const std::function<Volume(const QString &folder)> &volumeAt);
};
