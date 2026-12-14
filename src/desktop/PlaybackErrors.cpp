#include "PlaybackErrors.h"
#include <QCoreApplication>
#include <mpv/client.h>

QString playbackFailure(int mpvError, const QString &fileName) {
    const auto name = fileName.isEmpty() ? QCoreApplication::translate("Playback", "this file")
                                         : QStringLiteral("“%1”").arg(fileName);
    switch (mpvError) {
    case MPV_ERROR_UNKNOWN_FORMAT:
        return QCoreApplication::translate("Playback",
            "Player can’t read %1. The file may be damaged or incomplete, such as an unfinished download or copy.").arg(name);
    case MPV_ERROR_LOADING_FAILED:
        return QCoreApplication::translate("Playback",
            "Player couldn’t open %1. Check that the file is still there and that you can read it.").arg(name);
    case MPV_ERROR_NOTHING_TO_PLAY:
        return QCoreApplication::translate("Playback", "%1 has no audio or video that Player can play.").arg(name);
    default:
        return QCoreApplication::translate("Playback", "Player couldn’t play %1: %2.")
            .arg(name, QString::fromUtf8(mpv_error_string(mpvError)));
    }
}
