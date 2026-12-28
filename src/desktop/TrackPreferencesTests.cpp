#include "TrackPreferences.h"
#include <QCoreApplication>
#include <QDebug>
#include <QSettings>
#include <QTemporaryDir>

#define CHECK(test) do { if (!(test)) { qCritical() << __LINE__ << #test; return 1; } } while (false)

static QVariantMap track(int id, const QString &language = "eng",
                         const QString &title = {}, QVariantMap flags = {}) {
    flags.insert("trackId", id);
    flags.insert("lang", language);
    flags.insert("title", title);
    flags.insert("key", QString::number(id));
    return flags;
}

static void setRemembers(bool audio, bool on) {
    QSettings().setValue(audio ? "playbackSettings/rememberAudioChoice" : "playbackSettings/rememberSubtitleChoice", on);
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir dir;
    CHECK(dir.isValid());
    app.setOrganizationName("PlayerTrackTests");
    app.setApplicationName("Temporary");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path());

    using Choices = TrackPreferences;
    const auto english = track(1);
    const auto spanish = track(2, "spa");
    const auto forced = track(3, "en", {}, {{"forced", true}, {"default", true}});
    const auto sdh = track(4, "en", "English SDH");
    const auto cc = track(5, "en", {}, {{"hearing-impaired", true}});
    const auto description = track(6, "en", {}, {{"visual-impaired", true}});
    const auto commentary = track(7, "en", "Director's Commentary");
    const auto preferred = track(8, "en", {}, {{"default", true}});
    const auto selected = track(9, "en", {}, {{"selected", true}});

    Choices::remember(true, track(2, "spa", {}, {{"codec", "aac"}}));
    CHECK(Choices::preferred(true, {track(1, "es", {}, {{"codec", "ac3"}}), selected}, {}) == 1);
    CHECK(Choices::preferred(true, {english, spanish}, "1") == 1);
    CHECK(Choices::preferred(true, {english}, {}) == -1);
    CHECK(Choices::preferred(true, {english, spanish}, "missing") == 2);
    CHECK(Choices::preferred(false, {english, spanish}, {}) == -1);

    Choices::remember(false, {});
    CHECK(Choices::preferred(false, {english}, "1") == 1);
    CHECK(Choices::preferred(false, {english}, {}) == 0);
    Choices::remember(false, english);
    CHECK(Choices::preferred(false, {english}, "off") == 0);
    CHECK(Choices::preferred(false, {forced, sdh, english}, {}) == 1);
    CHECK(Choices::preferred(false, {forced, sdh}, {}) == -1);
    Choices::remember(false, sdh);
    CHECK(Choices::preferred(false, {forced, english, cc}, {}) == 5);
    Choices::remember(false, forced);
    CHECK(Choices::preferred(false, {english, forced}, {}) == 3);
    Choices::remember(true, english);
    CHECK(Choices::preferred(true, {description, commentary, english}, {}) == 1);
    Choices::remember(true, commentary);
    CHECK(Choices::preferred(true, {english, commentary}, {}) == 7);
    Choices::remember(true, track(10, "en", "Audio description"));
    CHECK(Choices::preferred(true, {english, description}, {}) == 6);
    Choices::remember(false, track(1, "eng", "Full dialogue"));
    CHECK(Choices::preferred(false, {preferred, track(11, "en", " FULL Dialogue ")}, {}) == 11);
    CHECK(Choices::preferred(false, {selected, preferred}, {}) == 8);
    CHECK(Choices::preferred(false, {english, selected}, {}) == 9);
    CHECK(Choices::preferred(false, {track(12), english}, {}) == 12);

    for (const auto &pair : QStringList{"eng/en", "spa/es", "fre/fra", "ger/deu", "pt-BR/por", "es_MX/spa"}) {
        Choices::remember(true, track(1, pair.section('/', 0, 0)));
        CHECK(Choices::preferred(true, {track(5, pair.section('/', 1, 1))}, {}) == 5);
    }
    for (const auto &language : QStringList{"", "und", "unknown", "zxx", "mul"}) {
        Choices::remember(false, {});
        Choices::remember(false, track(1, language));
        CHECK(Choices::summary(false).isEmpty());
        CHECK(Choices::preferred(false, {track(1, language)}, {}) == -1);
    }

    Choices::remember(false, spanish);
    const auto generated = track(13, "ja", "Japanese · Transcribed", {{"generated", true}});
    Choices::remember(false, generated);
    CHECK(Choices::preferred(false, {english, spanish, generated}, "13") == 13);
    CHECK(Choices::preferred(false, {english, spanish}, {}) == 2);
    Choices::remember(true, spanish);
    setRemembers(true, false);
    Choices::remember(true, english);
    CHECK(Choices::preferred(true, {spanish, english}, {}) == -1);
    CHECK(Choices::preferred(true, {spanish, english}, "1") == 1);
    CHECK(Choices::preferred(false, {english}, "off") == 0);
    // The subtitle switch is its own, so subtitles are still remembered.
    CHECK(Choices::remembers(false) && Choices::preferred(false, {english, spanish}, {}) == 2);
    setRemembers(true, true);
    CHECK(Choices::preferred(true, {spanish, english}, {}) == 2);
    CHECK(Choices::summary(true) == "Spanish");
    CHECK(Choices::subtitleLanguage().isEmpty() && Choices::defaultSubtitleLanguage() == "es");
    QSettings settings;
    settings.setValue("openSubtitles/language", "es");
    Choices::remember(false, english);
    CHECK(Choices::defaultSubtitleLanguage() == "es");
    CHECK(Choices::preferred(false, {english, spanish}, {}) == 2);
    CHECK(Choices::preferred(false, {english, spanish}, "1") == 1);
    CHECK(Choices::preferred(false, {english, spanish}, "off") == 0);
    CHECK(Choices::preferred(false, {english}, {}) == -1);
    Choices::remember(false, {});
    CHECK(Choices::preferred(false, {english, spanish}, {}) == 0);
    CHECK(Choices::defaultSubtitleLanguage() == "es");
    settings.setValue("playbackSettings/subtitleLanguage", "pt-br");
    setRemembers(false, false);
    CHECK(Choices::preferred(false, {english, spanish, track(3, "por")}, {}) == 3);
    CHECK(Choices::preferred(true, {english, spanish, track(3, "por")}, {}) == 2);
    settings.setValue("playbackSettings/subtitleLanguage", "auto");
    CHECK(Choices::defaultSubtitleLanguage().isEmpty());
    Choices::remember(false, sdh);
    CHECK(Choices::summary(false) == "Off");
    setRemembers(false, true);
    Choices::remember(false, sdh);
    CHECK(Choices::defaultSubtitleLanguage() == "en");
    CHECK(Choices::preferred(false, {english, spanish, sdh}, {}) == 4);
    CHECK(Choices::preferred(true, {english, spanish}, {}) == 2);
    Choices::clear(true);
    CHECK(Choices::preferred(true, {spanish, english}, {}) == -1);
    CHECK(Choices::summary(true).isEmpty() && Choices::summary(false) == QStringLiteral("English \u00b7 SDH/CC"));
    Choices::clear(false);
    CHECK(Choices::summary(false).isEmpty());

    // The second subtitle follows its own language, never takes the main track, and is otherwise Off.
    {
        setRemembers(false, true);
        const auto french = track(10, "fra");
        CHECK(Choices::preferredSecond({english, spanish}, {}, 1) == 0);
        Choices::rememberSecond(spanish);
        CHECK(Choices::preferredSecond({english, spanish}, {}, 1) == 2);
        CHECK(Choices::preferredSecond({english, spanish}, {}, 2) == 0);
        CHECK(Choices::preferredSecond({english, french}, {}, 1) == 0);
        CHECK(Choices::preferredSecond({english, spanish, french}, "10", 1) == 10);
        CHECK(Choices::preferredSecond({english, spanish}, "off", 1) == 0);
        CHECK(Choices::preferredSecond({english, spanish}, "1", 1) == 0);
        CHECK(Choices::preferredSecond({english, spanish}, "missing", 1) == 2);
        // The main track's own choice is separate, and the summary names both.
        CHECK(Choices::summary(false) == "File default, second subtitle Spanish");
        Choices::remember(false, english);
        CHECK(Choices::summary(false) == "English, second subtitle Spanish");
        CHECK(Choices::summary(true).isEmpty() || !Choices::summary(true).contains("second"));
        settings.remove("trackChoices/subtitles");
        setRemembers(false, false);
        CHECK(Choices::preferredSecond({english, spanish}, {}, 1) == 0);
        Choices::rememberSecond(english);
        setRemembers(false, true);
        CHECK(Choices::preferredSecond({english, spanish}, {}, 1) == 2);
        Choices::clear(false);
        CHECK(Choices::preferredSecond({english, spanish}, {}, 1) == 0);
    }

    // Earlier versions had one switch for both. Each new one starts with its value and keeps the choices.
    for (const bool on : {false, true}) {
        settings.remove("playbackSettings/rememberAudioChoice");
        settings.remove("playbackSettings/rememberSubtitleChoice");
        settings.remove("playbackSettings/rememberTrackChoices");
        CHECK(Choices::remembers(true) && Choices::remembers(false));
        Choices::remember(true, spanish);
        Choices::remember(false, {});
        settings.setValue("playbackSettings/rememberTrackChoices", on);
        CHECK(Choices::remembers(true) == on && Choices::remembers(false) == on);
        CHECK(Choices::summary(true) == "Spanish" && Choices::summary(false) == "Off");
        CHECK(Choices::preferred(true, {english, spanish}, {}) == (on ? 2 : -1));
        CHECK(Choices::preferred(true, {english, spanish}, "1") == 1);
        // Once set, a switch no longer follows the old one, and the other is unaffected.
        setRemembers(true, !on);
        CHECK(Choices::remembers(true) == !on && Choices::remembers(false) == on);
    }
    return 0;
}
