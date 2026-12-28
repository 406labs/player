#include "TrackPreferences.h"
#include "SubtitleLanguage.h"
#include <QCoreApplication>
#include <QLocale>
#include <QRegularExpression>
#include <QSettings>

namespace {
QString settingsKey(bool audio) {
    return audio ? "trackChoices/audio" : "trackChoices/subtitles";
}

const QString secondKey = QStringLiteral("trackChoices/secondSubtitles");

QString switchKey(bool audio) {
    return audio ? "playbackSettings/rememberAudioChoice" : "playbackSettings/rememberSubtitleChoice";
}

// Only carry semantic choices between files. A track ID, codec or release-specific
// stream order is not a reliable substitute for a language tag.
QVariantMap preference(const QVariantMap &track) {
    const auto tag = track.value("lang").toString().trimmed().toLower()
                         .section('-', 0, 0).section('_', 0, 0);
    const auto code = QLocale::languageToCode(QLocale::codeToLanguage(tag));
    if (code.size() != 2) return {};
    const auto title = track.value("title").toString().trimmed().toLower();
    static const QRegularExpression hearing(R"(\b(sdh|cc|hearing.impaired)\b)");
    static const QRegularExpression description(R"(\b(audio.description|descriptive.audio)\b)");
    static const QRegularExpression commentary(R"(\bcommentary\b)");
    return {
        {"language", code}, {"name", title}, {"forced", track.value("forced").toBool()},
        {"hearing", track.value("hearing-impaired").toBool() || title.contains(hearing)},
        {"description", track.value("visual-impaired").toBool() || title.contains(description)},
        {"commentary", track.value("commentary").toBool() || title.contains(commentary)}
    };
}
}

void TrackPreferences::remember(bool audio, const QVariantMap &track) {
    if (!audio && track.value("generated").toBool()) return;
    if (!remembers(audio)) return;
    QSettings settings;
    auto choice = preference(track);
    if (!audio && track.isEmpty()) choice.insert("off", true);
    if (choice.isEmpty()) settings.remove(settingsKey(audio));
    else settings.setValue(settingsKey(audio), choice);
}

void TrackPreferences::rememberSecond(const QVariantMap &track) {
    if (track.value("generated").toBool() || !remembers(false)) return;
    const auto choice = preference(track);
    QSettings settings;
    if (choice.isEmpty()) settings.remove(secondKey);
    else settings.setValue(secondKey, choice);
}

int TrackPreferences::preferredSecond(const QVariantList &tracks, const QString &savedKey, int mainId) {
    if (savedKey == "off") return 0;
    if (!savedKey.isEmpty()) {
        for (const auto &entry : tracks) {
            const auto track = entry.toMap();
            const int id = track.value("trackId").toInt();
            if (track.value("key") == savedKey) return id == mainId ? 0 : id;
        }
    }
    auto choice = remembers(false) ? QSettings().value(secondKey).toMap() : QVariantMap{};
    const auto name = choice.take("name").toString();
    if (choice.value("language").toString().isEmpty()) return 0;
    int best = 0, bestRank = -1;
    for (const auto &entry : tracks) {
        const auto track = entry.toMap();
        const int id = track.value("trackId").toInt();
        auto candidate = preference(track);
        const auto title = candidate.take("name").toString();
        if (id == mainId || candidate != choice) continue;
        const int rank = (!name.isEmpty() && title == name ? 2 : 0) + (track.value("default").toBool() ? 1 : 0);
        if (rank > bestRank) {
            best = id;
            bestRank = rank;
        }
    }
    return best;
}

QString TrackPreferences::subtitleLanguage() {
    QSettings settings;
    // Read the former search preference until the viewer chooses a language
    // (or Automatic) in Subtitles. An individual track never writes this key.
    const auto code = settings.value("playbackSettings/subtitleLanguage",
                                     settings.value("openSubtitles/language")).toString();
    return SubtitleLanguage::choices().contains(code) ? code : QString();
}

QString TrackPreferences::defaultSubtitleLanguage() {
    const auto language = subtitleLanguage();
    if (!language.isEmpty() || !remembers(false)) return language;
    return QSettings().value(settingsKey(false)).toMap().value("language").toString();
}

int TrackPreferences::preferred(bool audio, const QVariantList &tracks, const QString &savedKey) {
    if (!audio && savedKey == "off") return 0;
    if (!savedKey.isEmpty()) {
        for (const auto &entry : tracks) {
            const auto track = entry.toMap();
            if (track.value("key") == savedKey) return track.value("trackId").toInt();
        }
    }

    auto choice = remembers(audio) ? QSettings().value(settingsKey(audio)).toMap() : QVariantMap{};
    if (!audio && choice.value("off").toBool()) return 0;
    if (!audio) {
        const auto language = subtitleLanguage().section('-', 0, 0);
        if (!language.isEmpty() && choice.value("language") != language)
            choice = preference({{"lang", language}});
    }
    const auto name = choice.take("name").toString();
    if (choice.value("language").toString().isEmpty()) return -1;

    int best = -1, bestRank = -1;
    for (const auto &entry : tracks) {
        const auto track = entry.toMap();
        auto candidate = preference(track);
        const auto title = candidate.take("name").toString();
        if (candidate != choice) continue;
        const int rank = (!name.isEmpty() && title == name ? 4 : 0)
            + (track.value("default").toBool() ? 2 : 0) + (track.value("selected").toBool() ? 1 : 0);
        if (rank > bestRank) {
            best = track.value("trackId").toInt();
            bestRank = rank;
        }
    }
    return best;
}

namespace {
QString tr(const char *label) { return QCoreApplication::translate("TrackPreferences", label); }

QString describe(const QVariantMap &choice) {
    if (choice.isEmpty()) return {};
    if (choice.value("off").toBool()) return tr("Off");
    const auto code = choice.value("language").toString();
    QStringList parts{QLocale::languageToString(QLocale::codeToLanguage(code))};
    if (choice.value("forced").toBool()) parts << tr("Forced");
    if (choice.value("hearing").toBool()) parts << tr("SDH/CC");
    if (choice.value("description").toBool()) parts << tr("Audio description");
    if (choice.value("commentary").toBool()) parts << tr("Commentary");
    return parts.join(QStringLiteral(" \u00b7 "));
}
}

QString TrackPreferences::summary(bool audio) {
    QSettings settings;
    const auto main = describe(settings.value(settingsKey(audio)).toMap());
    const auto second = audio ? QString() : describe(settings.value(secondKey).toMap());
    if (second.isEmpty()) return main;
    // The main track may still be left to each file.
    return tr("%1, second subtitle %2").arg(main.isEmpty() ? tr("File default") : main, second);
}

bool TrackPreferences::remembers(bool audio) {
    QSettings settings;
    // One switch covered both until it was split. Each new one starts with its value.
    return settings.value(switchKey(audio), settings.value("playbackSettings/rememberTrackChoices", true)).toBool();
}

void TrackPreferences::clear(bool audio) {
    QSettings().remove(settingsKey(audio));
    if (!audio) QSettings().remove(secondKey);
}
