#include "SwiftPreferences.h"
#include "LinuxPreferences.h"
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSettings>

// Read only the playback and UI sections. Do not turn on file tagging,
// external requests or credential access as part of a settings migration.
bool importSwiftPreferences(const QString &copy, QSettings &destination, bool linuxProfile) {
    if (!QFileInfo(copy).isFile()) return false;
    QVariantMap source;
    if (linuxProfile) {
        if (!LinuxPreferences::read(copy, source)) return false;
    } else {
        QSettings plist(QFileInfo(copy).absoluteFilePath(), QSettings::NativeFormat);
        plist.setFallbacksEnabled(false);
        for (auto key : {"appearancePreferences", "playbackPreferences", "themes", "trackPreferences", "controllerLayout"})
            if (plist.contains(key)) source.insert(key, plist.value(key));
        if (plist.status() != QSettings::NoError) return false;
    }
    const auto appearance = source.value("appearancePreferences").toMap();
    const auto playback = source.value("playbackPreferences").toMap();
    const auto layout = QJsonDocument::fromJson(source.value("controllerLayout").toByteArray());
    const auto themes = QJsonDocument::fromJson(source.value("themes").toByteArray());
    const auto tracks = QJsonDocument::fromJson(source.value("trackPreferences").toByteArray());
    // Older single-palette skins need Swift's legacy conversion first.
    if ((!linuxProfile && appearance.value("themeVersion").toInt() != 3)
        || (source.contains("controllerLayout") && !layout.isObject())
        || (source.contains("themes") && !themes.isArray())
        || (source.contains("trackPreferences") && !tracks.isObject())) return false;

    QVariantList custom;
    QStringList ids{"Mineral", "Graphite", "Paper"};
    const QRegularExpression hex("^[0-9a-fA-F]{6}$");
    for (const auto &theme : themes.array()) {
        const auto entry = theme.toObject();
        const auto id = entry["id"].toString();
        const auto name = entry["name"].toString().trimmed();
        if (!id.startsWith("custom:") || ids.contains(id) || name.isEmpty()) return false;
        QVariantMap palette{{"name", name}};
        for (const QString mode : {QStringLiteral("light"), QStringLiteral("dark")}) {
            const auto colors = entry[mode].toObject();
            const auto accent = colors["accent"].toString();
            const auto background = colors["background"].toString();
            if (!hex.match(accent).hasMatch() || !hex.match(background).hasMatch()) return false;
            palette[mode] = "#" + background;
            palette[mode + "Accent"] = "#" + accent;
        }
        ids << id;
        custom << palette;
    }
    const auto index = [](const QStringList &options, const QVariant &value, int fallback = 0) {
        const auto i = options.indexOf(value.toString());
        return i < 0 ? fallback : int(i);
    };
    const QVariantMap style{
        {"selected", index(ids, appearance["skin"])}, {"custom", custom},
        {"mode", index({"System", "Light", "Dark"}, appearance["appearance"], 2)}
    };
    const auto controls = layout.object();
    QVariantMap controller{
        {"height", qBound(48, appearance.value("height", 48).toInt(), 140)},
        {"previous", appearance.value("previousNext", true).toBool()},
        {"episodes", controls["showEpisodesButton"].toBool(true)},
        {"arrangement", index({"inline", "timelineAbove"}, controls["arrangement"].toString())},
        {"size", index({"small", "regular", "large"}, controls["size"].toString(), 1)},
        {"gap", qBound(0., controls["spacing"].toDouble(), 8.)},
        {"thickness", qBound(2., controls["progressHeight"].toDouble(8), 16.)},
        {"time", index({"duration", "remaining", "elapsed", "hidden"}, controls["timeDisplay"].toString())}
    };
    if (controls.contains("visibleButtons")) {
        if (!controls["visibleButtons"].isArray()) return false;
        const auto buttons = controls["visibleButtons"].toArray();
        controller["skip"] = buttons.contains("seek");
        controller["volume"] = buttons.contains("volume");
        controller["audio"] = buttons.contains("audio");
        controller["cc"] = buttons.contains("subtitles");
        controller["pip"] = buttons.contains("pictureInPicture");
        controller["full"] = buttons.contains("fullscreen");
    }

    const auto put = [&](const QString &key, const QVariant &value) {
        if (!destination.contains(key)) destination.setValue(key, value);
    };
    put("playbackSettings/appearance", style);
    put("playbackSettings/controller", controller);
    const auto choices = tracks.object();
    for (const auto kind : {QStringLiteral("audio"), QStringLiteral("subtitles")}) {
        const auto key = "trackChoices/" + kind;
        if (kind == "subtitles" && choices["subtitlesOff"].toBool()) {
            put(key, QVariantMap{{"off", true}});
            continue;
        }
        const auto track = choices[kind].toObject();
        const auto language = track["language"].toString();
        if (language.size() != 2) continue;
        put(key, QVariantMap{{"language", language}, {"name", track["name"].toString()},
            {"forced", track["forced"].toBool()}, {"hearing", track["hearingImpaired"].toBool()},
            {"description", track["visualImpaired"].toBool()}, {"commentary", track["commentary"].toBool()}});
    }
    for (auto key : {"rememberVolume", "rememberTrackChoices", "subtitleFont", "subtitleSize",
                     "subtitleOutline", "subtitleBackground", "subtitlePosition", "overrideASS"})
        if (playback.contains(key)) put(QStringLiteral("playbackSettings/") + key, playback[key]);
    if (playback.contains("timelinePreviews")) put("playbackSettings/previews", playback["timelinePreviews"].toBool());
    if (playback.contains("volume")) put("volume", qBound(0, playback["volume"].toInt(), 100));
    if (playback.contains("unmutedVolume")) put("unmuted", qBound(1, playback["unmutedVolume"].toInt(), 100));
    const QStringList policies{"ask", "always", "history", "never"};
    put("completion", policies.at(index(policies, playback["nextFileBehavior"])));
    put("playbackSettings/quality", index({"automatic", "efficient", "highQuality"}, playback["videoRenderingQuality"], 1));
    put("segments/intro", playback.value("autoSkipIntros", false).toBool());
    put("segments/outro", playback.value("autoSkipOutros", false).toBool());
    put("segments/limit", qBound(0, playback.value("fingerprintStorageMB", 100).toInt(), 1000));
    destination.sync();
    return destination.status() == QSettings::NoError;
}
