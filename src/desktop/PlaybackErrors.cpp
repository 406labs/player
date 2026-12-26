#include "PlaybackErrors.h"
#include <QCoreApplication>
#include <QHash>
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

QString audioFormat(const QString &codec) {
    static const QHash<QString, QString> names{
        {"ac4", "AC-4"}, {"mpegh_3d_audio", "MPEG-H 3D Audio"}, {"apple_apac", "Apple Positional Audio"},
        {"aac", "AAC"}, {"ac3", "Dolby Digital"}, {"eac3", "Dolby Digital Plus"}, {"truehd", "Dolby TrueHD"},
        {"dts", "DTS"}, {"mp3", "MP3"}, {"opus", "Opus"}, {"vorbis", "Vorbis"}, {"flac", "FLAC"}, {"alac", "ALAC"}};
    return names.value(codec, codec);
}

QString undecodableAudio(const QStringList &codecs) {
    QStringList formats;
    for (const auto &codec : codecs) formats.append(audioFormat(codec));
    formats.removeAll(QString());
    formats.removeDuplicates();
    const auto text = QCoreApplication::translate("Playback", "There’s no sound because Player can’t decode this video’s audio%1.");
    return text.arg(formats.isEmpty() ? QString() : " (" + formats.join(", ") + ")");
}
