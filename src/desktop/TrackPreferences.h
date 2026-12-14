#pragma once

#include <QVariant>

class TrackPreferences {
public:
    static void remember(bool audio, const QVariantMap &track);
    // -1 leaves mpv's default unchanged, 0 explicitly disables subtitles.
    static int preferred(bool audio, const QVariantList &tracks, const QString &savedKey);
    static QString summary(bool audio);
    static void clear();
};
