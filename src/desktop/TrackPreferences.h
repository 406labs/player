#pragma once

#include <QVariant>

class TrackPreferences {
public:
    static void remember(bool audio, const QVariantMap &track);
    // -1 leaves mpv's default unchanged, 0 explicitly disables subtitles.
    static int preferred(bool audio, const QVariantList &tracks, const QString &savedKey);
    // The second subtitle has its own choice. It is Off unless a track matches, and never the main track.
    static void rememberSecond(const QVariantMap &track);
    static int preferredSecond(const QVariantList &tracks, const QString &savedKey, int mainId);
    static QString subtitleLanguage();
    static QString defaultSubtitleLanguage();
    static QString summary(bool audio);
    // Whether new files start with the last choice. Audio and subtitles each have a switch.
    static bool remembers(bool audio);
    static void clear(bool audio);
};
