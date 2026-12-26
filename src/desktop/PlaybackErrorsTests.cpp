#include "PlaybackErrors.h"
#include <QDebug>
#include <mpv/client.h>
#define CHECK(test) do { if (!(test)) { qCritical() << __LINE__ << #test; return 1; } } while (false)

int main() {
    const QString name = "Tokyo Revengers S04E11.mp4";
    // A truncated MP4 without its index reaches mpv as an unknown format.
    const auto damaged = playbackFailure(MPV_ERROR_UNKNOWN_FORMAT, name);
    CHECK(damaged.contains("“" + name + "”") && damaged.contains("damaged or incomplete"));
    CHECK(!damaged.contains("unrecognized file format"));
    CHECK(playbackFailure(MPV_ERROR_LOADING_FAILED, name).contains("still there"));
    CHECK(playbackFailure(MPV_ERROR_NOTHING_TO_PLAY, name).startsWith("“" + name + "” has no audio or video"));
    // Other engine errors keep mpv's own description.
    CHECK(playbackFailure(MPV_ERROR_AO_INIT_FAILED, name).endsWith(QString::fromUtf8(mpv_error_string(MPV_ERROR_AO_INIT_FAILED)) + "."));
    CHECK(playbackFailure(MPV_ERROR_UNKNOWN_FORMAT, {}).contains("Player can’t read this file."));

    CHECK(audioFormat("ac4") == "AC-4" && audioFormat("mpegh_3d_audio") == "MPEG-H 3D Audio");
    CHECK(audioFormat("smv") == "smv");
    CHECK(undecodableAudio({"ac4"}).endsWith("can’t decode this video’s audio (AC-4)."));
    // Each format is named once.
    CHECK(undecodableAudio({"ac4", "mpegh_3d_audio", "ac4"}).endsWith("(AC-4, MPEG-H 3D Audio)."));
    // mpv has no name for a format FFmpeg doesn't know.
    CHECK(undecodableAudio({""}).endsWith("can’t decode this video’s audio."));
}
