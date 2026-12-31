#pragma once
#include "DriveQuestion.h"
#include "MediaProcess.h"
#include "PlaybackStore.h"
#include <functional>

// The tracks subtitles can be made from in a video that isn't open. They have the fields
// and keys they get when Player opens it.
struct VideoTracks {
    bool hasVideo = false;
    double duration = 0, start = 0;
    QVariantList audio, subtitles;

    using Done = std::function<void(const VideoTracks &)>;
    // Doesn't wait. Clearing the slot with MediaExtraction::stop and dropping the question cancels it.
    static void read(QObject *owner, MediaProcess *&slot, DriveQuestion &asking, const QString &video, const PlaybackRecord &record, Done done);
    // These three ask the drive.
    static VideoTracks parse(const QByteArray &probe, const QString &video, const PlaybackRecord &record);
    // The subtitle files next to a video that playback would load with it.
    static QStringList beside(const QString &video);
    // Adds those, and the ones that were added to the video or made for it.
    void addOutside(const QString &video, const PlaybackRecord &record);
    // Adds a subtitle file, or updates it if it's there already.
    void add(const QString &subtitle, const QString &video, const PlaybackRecord &record);
    bool has(const QString &subtitle) const;
    static QStringList probeArguments(const QString &video);
};
