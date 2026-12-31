#include "Preferences.h"
#include "Playback.h"
#include "SubtitleLanguage.h"
#include "TrackPreferences.h"
#include "TranscriptionLanguage.h"
#include <cmath>
#include <QTimer>
#include <QFontMetricsF>
#include <QDir>
#include <QFileDialog>
#include <QStandardPaths>
#ifdef Q_OS_MACOS
#include <IOKit/ps/IOPowerSources.h>
#include <IOKit/ps/IOPSKeys.h>
#elif defined(Q_OS_WIN)
#include <qt_windows.h>
#include <shlobj.h>
#else
#include "PowerSupply.h"
#endif

// Saved by name so the settings file stays readable.
static const char *const bandKeys[] = {"equalizerBass", "equalizerLowMids", "equalizerMids", "equalizerPresence", "equalizerTreble"};

static bool onBattery() {
#ifdef Q_OS_MACOS
    auto info = IOPSCopyPowerSourcesInfo();
    if (!info) return false;
    auto source = IOPSGetProvidingPowerSourceType(info);
    const bool battery = source && CFEqual(source, CFSTR(kIOPSBatteryPowerValue));
    CFRelease(info);
    return battery;
#elif defined(Q_OS_WIN)
    SYSTEM_POWER_STATUS status{};
    return GetSystemPowerStatus(&status) && status.ACLineStatus == 0;
#else
    return linuxOnBattery("/sys/class/power_supply");
#endif
}

bool Preferences::applyProfile(bool efficient) {
    // mpv's CPU surface cannot use the high-quality OpenGL filters.
    efficient = efficient || softwareVideo;
    if (activeProfile == int(efficient)) return false;
    activeProfile = efficient;
    auto set = [this](const char *key, const char *value) {
        if (mpv_set_property_string(player.videoHandle(), key, value) < 0)
            qWarning("Unavailable video option %s", key);
    };
    set("scale", efficient ? "bilinear" : "lanczos");
    set("cscale", efficient ? "bilinear" : "");
    set("dscale", efficient ? "bilinear" : "hermite");
    for (auto key : {"sigmoid-upscaling", "correct-downscaling", "linear-downscaling"})
        set(key, efficient ? "no" : "yes");
    return true;
}

void Preferences::powerSourceChanged(bool battery) {
    // Only a power-driven change in Automatic gets a card, including while paused.
    if (softwareVideo || quality != 0 || !applyProfile(battery) || !player.loaded) return;
    emit player.indicatorRequested(battery ? "leaf" : "powerplug",
                                   battery ? tr("Efficient") : tr("High Quality"), -1);
}

static QTimer *watchPower(Preferences *prefs) {
#ifdef Q_OS_MACOS
    auto source = IOPSCreateLimitedPowerNotification([](void *context) {
        static_cast<Preferences *>(context)->powerSourceChanged(onBattery());
    }, prefs);
    if (source) {
        CFRunLoopAddSource(CFRunLoopGetMain(), source, kCFRunLoopCommonModes);
        QObject::connect(prefs, &QObject::destroyed, [source] {
            CFRunLoopSourceInvalidate(source);
            CFRelease(source);
        });
        return nullptr;
    }
#endif
    auto *timer = new QTimer(prefs);
    timer->setInterval(10000);
    QObject::connect(timer, &QTimer::timeout, prefs, [prefs] { prefs->powerSourceChanged(onBattery()); });
    return timer;
}

Preferences::Preferences(Playback &player) : player(player) {
    // Older profiles could use Youtube without ever saving an appearance.
    // Record the fresh-install default separately so a later import can still set a theme.
    if (!settings.contains("playbackSettings/appearance") && !settings.contains("playbackSettings/defaultTheme")) {
        settings.setFallbacksEnabled(false);
        const bool fresh = settings.childGroups().isEmpty() && settings.childKeys().isEmpty();
        settings.setFallbacksEnabled(true);
        settings.setValue("playbackSettings/defaultTheme", fresh ? -1 : 3);
    }
    settings.beginGroup("playbackSettings");
    screenshotOverride = settings.value("screenshotFolder").toString();
    clipOverride = settings.value("clipFolder").toString();
    appearance = settings.value("appearance").toMap();
    if (!appearance.contains("selected")) appearance.insert("selected", settings.value("defaultTheme", 3));
    controller = settings.value("controller").toMap();
    connect(this, &Preferences::appearanceChanged, this, [this] { settings.setValue("appearance", appearance); });
    connect(this, &Preferences::controllerChanged, this, [this] { settings.setValue("controller", controller); });
    quality = qBound(0, settings.value("quality", 0).toInt(), 2);
    auto *poll = watchPower(this);
    const auto applySetting = [this, poll] {
        if (poll) {
            if (quality == 0 && !softwareVideo) poll->start(); else poll->stop();
        }
        applyProfile(quality == 1 || (quality == 0 && onBattery()));
    };
    connect(&player, &Playback::rendererConfigured, this, [this, applySetting](bool software) {
        if (softwareVideo == software) return;
        softwareVideo = software;
        applySetting();
        emit softwareVideoChanged();
    });
    connect(this, &Preferences::qualityChanged, this, [this, applySetting] {
        settings.setValue("quality", quality);
        applySetting();
    });
    applySetting();
    audioView = settings.value("audioView").toString();
    if (audioView != "mixtape" && audioView != "orbit" && audioView != "jellyfish") audioView = "horizon";
    audioColors = settings.value("audioColors").toString();
    if (audioColors != "artwork" && audioColors != "theme") audioColors = "original";
    audioIntensity = settings.value("audioIntensity").toString();
    if (audioIntensity != "gentle" && audioIntensity != "intense") audioIntensity = "normal";
    crossfade = qBound(0, settings.value("crossfade").toInt(), 12);
    player.setCrossfade(crossfade);
    equalizer = settings.value("equalizer").toString();
    if (equalizer != "bass" && equalizer != "vocal" && equalizer != "night" && equalizer != "custom") equalizer = "flat";
    for (size_t i = 0; i < custom.size(); ++i) custom[i] = qBound(-12, settings.value(bandKeys[i]).toInt(), 12);
    applyEqualizer();
    evenLoudness = settings.value("evenLoudness", false).toBool();
    player.setEvenLoudness(evenLoudness);
    rememberVolume = settings.value("rememberVolume", true).toBool();
    previews = settings.value("previews", true).toBool();
    rememberAspect = settings.value("rememberAspect", false).toBool();
    player.setRememberAspect(rememberAspect);
    keyContinues = settings.value("keyContinues", false).toBool();
    rememberAudioChoice = TrackPreferences::remembers(true);
    rememberSubtitleChoice = TrackPreferences::remembers(false);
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
    char *border = mpv_get_property_string(player.videoHandle(), "sub-border-style");
    supportsBackground = border != nullptr;
    mpv_free(border);

    connect(this, &Preferences::playbackChanged, this, [this] {
        settings.setValue("audioView", audioView);
        settings.setValue("audioColors", audioColors);
        settings.setValue("audioIntensity", audioIntensity);
        settings.setValue("crossfade", crossfade);
        this->player.setCrossfade(crossfade);
        settings.setValue("equalizer", equalizer);
        for (size_t i = 0; i < custom.size(); ++i) settings.setValue(bandKeys[i], custom[i]);
        applyEqualizer();
        settings.setValue("evenLoudness", evenLoudness);
        this->player.setEvenLoudness(evenLoudness);
        settings.setValue("previews", previews);
        settings.setValue("rememberAspect", rememberAspect);
        this->player.setRememberAspect(rememberAspect);
        settings.setValue("keyContinues", keyContinues);
        settings.setValue("rememberVolume", rememberVolume);
        settings.setValue("rememberAudioChoice", rememberAudioChoice);
        settings.setValue("rememberSubtitleChoice", rememberSubtitleChoice);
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
    connect(this, &Preferences::floatingControlsChanged, this, &Preferences::applyPosition);
    connect(this, &Preferences::clearanceChanged, this, &Preferences::applyPosition);
    // Between lines the position stays, so the next line doesn't jump.
    connect(&player, &Playback::secondLineChanged, this, [this](const QString &text) {
        if (text.isEmpty() || text == secondText) return;
        secondText = text;
        applyPosition();
    });
    applyStyle();
}

QVariantList Preferences::customBands() const {
    QVariantList bands;
    for (const int gain : custom) bands.append(gain);
    return bands;
}

void Preferences::applyEqualizer() {
    player.setEqualizer(equalizer == "custom" ? AudioEqualizer::Sound{custom} : AudioEqualizer::preset(equalizer));
}

void Preferences::setCustomBand(int band, int gain) {
    if (band < 0 || band >= int(custom.size())) return;
    gain = qBound(-12, gain, 12);
    if (custom[band] == gain && equalizer == "custom") return;
    custom[band] = gain;
    equalizer = "custom";
    emit playbackChanged();
}

void Preferences::resetCustomBands() {
    custom = {};
    emit playbackChanged();
}

void Preferences::applyStyle() {
    auto *mpv = player.videoHandle();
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
    double pos = qMin(subtitlePosition, 100 - qBound(0., clearance, 100.));
    // Changing ASS mode rebuilds the renderer and can leave paused captions
    // stuck behind the controls. Keep placement enabled throughout fullscreen
    // and PiP, and animate only sub-pos without blocking the UI thread.
    const char *mode = overrideASS ? "force" : floatingControls ? "yes" : "no";
    if (appliedASSMode != mode &&
        mpv_set_property_async(player.videoHandle(), 0, "sub-ass-override", MPV_FORMAT_STRING, &mode) >= 0)
        appliedASSMode = mode;
    if (appliedPosition != pos &&
        mpv_set_property_async(player.videoHandle(), 0, "sub-pos", MPV_FORMAT_DOUBLE, &pos) >= 0)
        appliedPosition = pos;
    // mpv puts the bottom of the second subtitle at this percentage of the height, so its first row moves up with every
    // row the line on screen has, and mpv keeps the rest on screen. So the position follows that line's rows: the font
    // size counts in 720ths of the height, as the font scales with the window, a row of sans-serif text reaches about
    // 0.925 of the size above its base, and each row above it starts a size and an outline higher. Above that comes the
    // gap mpv leaves below the main line, 4.6%, or the band of the controls and 1% more. Measured on mpv 0.42 from 270p
    // to 1080p, sizes 16 to 80, with one and two rows.
    const int count = secondRows();
    const double rows = (subtitleSize * (.925 + (count - 1)) + subtitleOutline * (count - 1)) / 7.2;
    const double clear = topClearance > 0 ? qBound(0., topClearance, 100.) + 1 : 0;
    double top = qMin(rows + qMax(4.6, clear), 150.);
    if (appliedTopPosition != top &&
        mpv_set_property_async(player.videoHandle(), 0, "secondary-sub-pos", MPV_FORMAT_DOUBLE, &top) >= 0)
        appliedTopPosition = top;
}

// Rows of the second subtitle's line: its own line breaks, and wrapping where a row is wider than the picture less
// mpv's side margins of 25 720ths each, measured in the same units as the font size.
int Preferences::secondRows() const {
    if (secondText.isEmpty()) return 1;
    QFont font(subtitleFont.trimmed().isEmpty() ? QStringLiteral("sans-serif") : subtitleFont.trimmed());
    font.setPixelSize(qMax(1, qRound(subtitleSize)));
    const QFontMetricsF metrics(font);
    const double width = qMax(1., 720 * qBound(.2, pictureAspect, 10.) - 50);
    int rows = 0;
    for (const auto &line : secondText.split('\n'))
        rows += qMax(1, int(std::ceil(metrics.horizontalAdvance(line.trimmed()) / width)));
    return qBound(1, rows, 8);
}

void Preferences::resetSubtitleAppearance() {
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

void Preferences::clearTrackChoice(bool audio) {
    TrackPreferences::clear(audio);
}

QStringList Preferences::subtitleLanguages() const {
    QStringList names;
    for (const auto &code : SubtitleLanguage::choices()) {
        if (code == "pt-br") names << tr("Portuguese (Brazil)");
        else if (code == "pt-pt") names << tr("Portuguese (Portugal)");
        else if (code == "zh-cn") names << tr("Chinese (simplified)");
        else if (code == "zh-tw") names << tr("Chinese (traditional)");
        else names << TranscriptionLanguage::name(code);
    }
    return names;
}

int Preferences::subtitleLanguage() const {
    return SubtitleLanguage::index(TrackPreferences::subtitleLanguage());
}

void Preferences::setSubtitleLanguage(int index) {
    if (index < -1 || index >= SubtitleLanguage::choices().size() || index == subtitleLanguage()) return;
    settings.setValue("subtitleLanguage", SubtitleLanguage::choices().value(index, "auto"));
    emit subtitleLanguageChanged();
}

int Preferences::subtitleSearchLanguage() const {
    const int index = SubtitleLanguage::index(TrackPreferences::defaultSubtitleLanguage());
    return index < 0 ? SubtitleLanguage::index("en") : index;
}

QString Preferences::screenshotFolder() {
    if (customScreenshotFolder()) return screenshotOverride;
    // It can change at any time, so every look asks anew.
    if (looking.waiting()) return usualScreenshots;
    QStringList candidates;
#ifdef Q_OS_MACOS
    if (auto value = CFPreferencesCopyAppValue(CFSTR("location"), CFSTR("com.apple.screencapture"))) {
        if (CFGetTypeID(value) == CFStringGetTypeID()) {
            auto path = QString::fromCFString(static_cast<CFStringRef>(value));
            if (path.startsWith("~/")) path.replace(0, 1, QDir::homePath());
            candidates << path;
        }
        CFRelease(value);
    }
#elif defined(Q_OS_WIN)
    PWSTR path = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Screenshots, 0, nullptr, &path)))
        candidates << QString::fromWCharArray(path);
    CoTaskMemFree(path);
#endif
    const auto pictures = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    if (!pictures.isEmpty()) candidates << QDir(pictures).filePath("Screenshots") << pictures;
    candidates << QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    looking.ask([candidates] {
        for (const auto &path : candidates) {
            const QFileInfo folder(path);
            if (folder.isAbsolute() && folder.isDir() && folder.isWritable()) return QDir::toNativeSeparators(path);
        }
        return QDir::toNativeSeparators(QDir::homePath());
    }, [this](const QString &found) {
        if (std::exchange(usualScreenshots, found) == found) return;
        // Whoever reads it right now gets the new one anyway.
        QMetaObject::invokeMethod(this, &Preferences::screenshotFolderChanged, Qt::QueuedConnection);
    });
    return usualScreenshots;
}

void Preferences::chooseScreenshotFolder() {
    const auto folder = QFileDialog::getExistingDirectory(nullptr, tr("Choose screenshot folder"), DriveQuestion::startFolder(screenshotFolder()));
    if (!folder.isEmpty()) setScreenshotFolder(folder);
}

void Preferences::setScreenshotFolder(const QString &folder) {
    screenshotOverride = QDir::toNativeSeparators(folder);
    if (customScreenshotFolder()) settings.setValue("screenshotFolder", screenshotOverride);
    else settings.remove("screenshotFolder");
    emit screenshotFolderChanged();
}

QString Preferences::clipFolder() const {
    if (customClipFolder()) return clipOverride;
    auto parent = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
    if (parent.isEmpty()) parent = QDir::homePath();
    return QDir::toNativeSeparators(QDir(parent).filePath("Player Clips"));
}

void Preferences::chooseClipFolder() {
    const auto folder = QFileDialog::getExistingDirectory(nullptr, tr("Choose clip folder"), DriveQuestion::startFolder(clipFolder()));
    if (!folder.isEmpty()) setClipFolder(folder);
}

void Preferences::setClipFolder(const QString &folder) {
    clipOverride = folder.isEmpty() ? QString() : QDir::toNativeSeparators(QDir::cleanPath(folder));
    if (customClipFolder()) settings.setValue("clipFolder", clipOverride);
    else settings.remove("clipFolder");
    emit clipFolderChanged();
}

void Preferences::restoreVideo() {
    setScreenshotFolder({});
    setClipFolder({});
    quality = 0;
    emit qualityChanged();
    previews = true;
    rememberAspect = keyContinues = false;
    player.setVideoPolicy("ask");
    emit playbackChanged();
}

void Preferences::restoreAudio() {
    audioView = "horizon";
    audioColors = "original";
    audioIntensity = "normal";
    crossfade = 0;
    equalizer = "flat";
    custom = {};
    evenLoudness = false;
    rememberVolume = rememberAudioChoice = true;
    clearTrackChoice(true);
    // Restore launch defaults without changing the volume of the current session.
    QSettings defaults;
    defaults.remove("volume");
    defaults.remove("unmuted");
    player.setAudioPolicy("ask");
    emit playbackChanged();
}

void Preferences::restoreSubtitles() {
    rememberSubtitleChoice = true;
    clearTrackChoice(false);
    setSubtitleLanguage(-1);
    emit playbackChanged();
    resetSubtitleAppearance();
}
