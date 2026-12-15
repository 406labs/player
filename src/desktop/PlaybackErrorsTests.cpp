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
}
