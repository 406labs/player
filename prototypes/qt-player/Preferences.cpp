#include "Preferences.h"
#include "Playback.h"
#include "TrackPreferences.h"
#include <cmath>

Preferences::Preferences(Playback &player) : player(player) {
    settings.beginGroup("playbackSettings");
    rememberVolume = settings.value("rememberVolume", true).toBool();
    previews = settings.value("previews", true).toBool();
    rememberTrackChoices = settings.value("rememberTrackChoices", true).toBool();
    subtitleFont = settings.value("subtitleFont", "sans-serif").toString();
    auto number = [this](const char *name, double value, double minimum, double maximum) {
        bool valid;
        const double n = settings.value(name).toDouble(&valid);
        return valid && std::isfinite(n) ? qBound(minimum, n, maximum) : value;
    };
    subtitleSize = number("subtitleSize", 40, 16, 80);
    subtitleOutline = number("subtitleOutline", 2, 0, 6);
    subtitleBackground = number("subtitleBackground", 0, 0, 1);
    subtitlePosition = number("subtitlePosition", 100, 0, 100);
    overrideASS = settings.value("overrideASS", false).toBool();
    char *border = mpv_get_property_string(player.handle(), "sub-border-style");
    supportsBackground = border != nullptr;
    mpv_free(border);

    connect(this, &Preferences::playbackChanged, this, [this] {
        settings.setValue("previews", previews);
        settings.setValue("rememberVolume", rememberVolume);
        settings.setValue("rememberTrackChoices", rememberTrackChoices);
        if (!previews) this->player.clearPreview();
    });
    connect(this, &Preferences::styleChanged, this, [this] {
        settings.setValue("subtitleFont", subtitleFont);
        settings.setValue("subtitleSize", subtitleSize);
        settings.setValue("subtitleOutline", subtitleOutline);
        settings.setValue("subtitleBackground", subtitleBackground);
        settings.setValue("subtitlePosition", subtitlePosition);
        settings.setValue("overrideASS", overrideASS);
        applyStyle();
    });
    connect(this, &Preferences::clearanceChanged, this, &Preferences::applyPosition);
    applyStyle();
}

void Preferences::applyStyle() {
    auto *mpv = player.handle();
    const auto family = subtitleFont.trimmed().toUtf8();
    mpv_set_property_string(mpv, "sub-font", family.isEmpty() ? "sans-serif" : family.constData());
    mpv_set_property(mpv, "sub-font-size", MPV_FORMAT_DOUBLE, &subtitleSize);
    // Older libmpv builds use the original outline name and lack background boxes.
    mpv_set_property(mpv, supportsBackground ? "sub-outline-size" : "sub-border-size",
                     MPV_FORMAT_DOUBLE, &subtitleOutline);
    if (supportsBackground) {
        mpv_set_property_string(mpv, "sub-border-style", subtitleBackground > 0 ? "background-box" : "outline-and-shadow");
        const auto color = "0.0/0.0/0.0/" + QByteArray::number(subtitleBackground);
        mpv_set_property_string(mpv, "sub-back-color", color.constData());
    }
    applyPosition();
}

void Preferences::applyPosition() {
    // Like PlayerModel, only raise captions that would be hidden by floating controls.
    // ASS "yes" permits placement without forcing our style onto the script.
    double pos = qMin(subtitlePosition, 100 - qBound(0., clearance, 100.));
    mpv_set_property(player.handle(), "sub-pos", MPV_FORMAT_DOUBLE, &pos);
    mpv_set_property_string(player.handle(), "sub-ass-override", overrideASS ? "force" : clearance > 0 ? "yes" : "no");
}

void Preferences::resetSubtitles() {
    subtitleFont = "sans-serif";
    subtitleSize = 40;
    subtitleOutline = 2;
    subtitleBackground = 0;
    subtitlePosition = 100;
    overrideASS = false;
    emit styleChanged();
}

QString Preferences::trackSummary(bool audio) const {
    return TrackPreferences::summary(audio);
}

void Preferences::clearTrackChoices() {
    TrackPreferences::clear();
}

void Preferences::resetPlayback() {
    rememberVolume = previews = rememberTrackChoices = true;
    clearTrackChoices();
    // Restore launch defaults without changing the volume of the current session.
    QSettings defaults;
    defaults.remove("volume");
    defaults.remove("unmuted");
    player.setPolicy("ask");
    emit playbackChanged();
}
