#include "SwiftPreferences.h"
#include "LinuxPreferences.h"
#include <QColor>
#include <QGuiApplication>
#include <QPalette>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSettings>
#include <cmath>

namespace {
const QRegularExpression hex("^[0-9a-fA-F]{6}$");

// Match LegacySkin.theme in the Mac app. Keep the original surface and
// generate only the missing variant, retaining hue and limiting saturation.
bool darkSurface(const QColor &color) {
    auto linear = [](double c) { return c <= .04045 ? c / 12.92 : std::pow((c + .055) / 1.055, 2.4); };
    const double l = .2126 * linear(color.redF()) + .7152 * linear(color.greenF()) + .0722 * linear(color.blueF());
    return 1.05 / (l + .05) >= (l + .05) / .05;
}

bool convertSkins(const QVariantMap &source, QVariantMap &appearance, QJsonArray &themes) {
    const auto skins = QJsonDocument::fromJson(source.value("customSkins").toByteArray());
    if (source.contains("customSkins") && !skins.isArray()) return false;
    for (QJsonValue skin : skins.array()) {
        const auto background = skin["background"].toString();
        const auto accent = skin["accent"].toString();
        if (!hex.match(background).hasMatch() || !hex.match(accent).hasMatch()) return false;
        const QColor color("#" + background);
        const bool light = skin["appearance"].isString() ? skin["appearance"] == "Light" : !darkSurface(color);
        const auto other = QColor::fromHsvF(color.hsvHueF(), qMin(color.hsvSaturationF(), .16f),
                                             light ? .12f : .96f).name().mid(1).toUpper();
        QJsonObject original{{"accent", accent}, {"background", background}};
        QJsonObject counterpart{{"accent", accent}, {"background", other}};
        if (skin["id"].toString() == appearance.value("skin").toString()) {
            if (!skin["appearance"].isString()) appearance["appearance"] = light ? "Light" : "Dark";
            appearance["originalBackground"] = background;
        }
        themes.append(QJsonObject{{"id", skin["id"]}, {"name", skin["name"]},
                                  {"light", light ? original : counterpart}, {"dark", light ? counterpart : original}});
    }
    return true;
}

void preserveEdits(const QVariantMap &appearance, QVariantList &custom, int &selected, int mode) {
    // Legacy overrides were separate from the saved skin. Preserve both.
    static const QList<QVariantMap> defaults{
        {{"name", "Mineral"}, {"light", "#E9EEF0"}, {"lightAccent", "#34778C"}, {"dark", "#152126"}, {"darkAccent", "#A8D4E0"}},
        {{"name", "Graphite"}, {"light", "#F0F1F3"}, {"lightAccent", "#70549F"}, {"dark", "#17191C"}, {"darkAccent", "#B9A7E8"}},
        {{"name", "Paper"}, {"light", "#EEECE7"}, {"lightAccent", "#956329"}, {"dark", "#25231F"}, {"darkAccent", "#DDA76B"}}
    };
    const auto saved = selected < defaults.size() ? defaults[selected] : custom[selected - defaults.size()].toMap();
    auto active = saved;
    if (selected >= defaults.size()) {
        const bool dark = mode == 2 || (mode == 0 && (!qobject_cast<QGuiApplication *>(QCoreApplication::instance())
                                                      || darkSurface(QGuiApplication::palette().window().color())));
        active[dark ? "dark" : "light"] = "#" + appearance.value("originalBackground").toString();
    }
    const auto accent = appearance.value("accent").toString();
    if (hex.match(accent).hasMatch() && "#" + accent != saved["darkAccent"].toString()
        && (accent != "F5A664" || appearance.contains("paletteVersion"))) {
        active["darkAccent"] = active["lightAccent"] = "#" + accent;
    }
    const auto overrides = appearance.value("backgrounds").toMap();
    for (const QString variant : {QStringLiteral("Light"), QStringLiteral("Dark")}) {
        const auto background = overrides.value(variant).toString();
        if (hex.match(background).hasMatch()) active[variant.toLower()] = "#" + background;
    }
    if (active == saved) return;
    QStringList names;
    for (const auto &item : custom) names.append(item.toMap().value("name").toString());
    const auto base = saved.value("name").toString() + " Custom";
    auto name = base;
    for (int n = 2; names.contains(name, Qt::CaseInsensitive); ++n) name = base + " " + QString::number(n);
    active["name"] = name;
    selected = int(defaults.size() + custom.size());
    custom.append(active);
}
}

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
        for (auto key : {"appearancePreferences", "playbackPreferences", "themes", "customSkins", "trackPreferences", "controllerLayout"})
            if (plist.contains(key)) source.insert(key, plist.value(key));
        if (plist.status() != QSettings::NoError) return false;
    }
    auto appearance = source.value("appearancePreferences").toMap();
    const auto playback = source.value("playbackPreferences").toMap();
    const auto layout = QJsonDocument::fromJson(source.value("controllerLayout").toByteArray());
    const auto themes = QJsonDocument::fromJson(source.value("themes").toByteArray());
    const auto tracks = QJsonDocument::fromJson(source.value("trackPreferences").toByteArray());
    bool validVersion = false;
    const int version = appearance.value("themeVersion", 0).toInt(&validVersion);
    const bool legacy = !linuxProfile && version < 3 && !source.contains("themes");
    if ((!linuxProfile && (!validVersion || version < 0 || version > 3))
        || (source.contains("controllerLayout") && !layout.isObject())
        || (source.contains("themes") && !themes.isArray())
        || (source.contains("trackPreferences") && !tracks.isObject())) return false;

    QVariantList custom;
    QStringList ids{"Mineral", "Graphite", "Paper"};
    QJsonArray entries = themes.array();
    if (legacy && !convertSkins(source, appearance, entries)) return false;
    for (const auto &theme : entries) {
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
    int selected = index(ids, appearance["skin"]);
    const int mode = index({"System", "Light", "Dark"}, appearance["appearance"], 2);
    if (legacy) preserveEdits(appearance, custom, selected, mode);
    const QVariantMap style{{"selected", selected}, {"custom", custom}, {"mode", mode}};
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
