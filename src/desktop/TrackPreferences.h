#pragma once

#include <QVariant>

class TrackPreferences {
public:
    static void remember(bool audio, const QVariantMap &track);
    // -1 leaves mpv's default unchanged, 0 explicitly disables subtitles.
    static int preferred(bool audio, const QVariantList &tracks, const QString &savedKey);
    static QString subtitleLanguage();
    static QString defaultSubtitleLanguage();
    static QString summary(bool audio);
    // Whether new files start with the last choice. Audio and subtitles each have a switch.
    static bool remembers(bool audio);
    static void setRemembers(bool audio, bool on);
    static void clear(bool audio);
};
