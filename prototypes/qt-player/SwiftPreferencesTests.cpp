#include "SwiftPreferences.h"
#include <QCoreApplication>
#include <QFile>
#include <QSettings>
#include <QTemporaryDir>

#define CHECK(test) do { if (!(test)) { qCritical() << __LINE__ << #test; return 1; } } while (false)

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir temp;
    CHECK(temp.isValid());
    const auto copy = temp.filePath("Preferences.plist");
    const auto output = temp.filePath("result.ini");
    QSettings source(copy, QSettings::NativeFormat);
    source.setValue("appearancePreferences", QVariantMap{{"themeVersion", 3}, {"skin", "custom:a"},
                    {"appearance", "Light"}, {"height", 62}, {"previousNext", false}});
    source.setValue("playbackPreferences", QVariantMap{{"volume", 99}, {"subtitleOutline", 3.5},
                    {"timelinePreviews", false}, {"nextFileBehavior", "never"}, {"videoRenderingQuality", "highQuality"}});
    source.setValue("controllerLayout", QByteArray(R"({"size":"small","timeDisplay":"remaining",
        "visibleButtons":["volume","pictureInPicture"],"spacing":22})"));
    source.setValue("finderPreferences", QVariantMap{{"tags", true}});
    source.setValue("trackPreferences", QByteArray(R"({"audio":{"language":"es","name":"main","visualImpaired":true},
                      "subtitlesOff":true})"));
    source.setValue("themes", QByteArray("invalid"));
    source.sync();
    QSettings destination(output, QSettings::IniFormat);
    CHECK(!importSwiftPreferences(copy, destination, false) && destination.allKeys().isEmpty());
    source.setValue("themes", QByteArray(R"([{"name":"A","id":"custom:a",
        "light":{"accent":"ABC123","background":"FFFFFF"},"dark":{"accent":"123ABC","background":"000000"}}])"));
    source.sync();
    QFile input(copy);
    CHECK(input.open(QIODevice::ReadOnly));
    const auto original = input.readAll();
    destination.setValue("volume", 30);
    CHECK(importSwiftPreferences(copy, destination, false));
    destination.setValue("completion", "always");
    const auto keys = destination.allKeys();
    CHECK(importSwiftPreferences(copy, destination, false) && destination.allKeys() == keys);
    CHECK(destination.value("volume").toInt() == 30 && destination.value("completion") == "always");
    CHECK(!destination.contains("finderPreferences"));
    const auto audio = destination.value("trackChoices/audio").toMap();
    CHECK(audio["language"] == "es" && audio["description"].toBool() && audio["name"] == "main");
    CHECK(destination.value("trackChoices/subtitles").toMap()["off"].toBool());
    CHECK(!destination.value("playbackSettings/previews", true).toBool());
    CHECK(destination.value("playbackSettings/quality").toInt() == 2);
    CHECK(destination.value("playbackSettings/subtitleOutline").toDouble() == 3.5);
    const auto layout = destination.value("playbackSettings/controller").toMap();
    CHECK(layout["time"] == 1 && layout["size"] == 0 && layout["gap"] == 8);
    CHECK(layout["pip"].toBool() && !layout["previous"].toBool() && !layout["full"].toBool());
    const auto style = destination.value("playbackSettings/appearance").toMap();
    CHECK(style["selected"] == 3 && style["mode"] == 1 && style["custom"].toList().size() == 1);
    const auto theme = style["custom"].toList().first().toMap();
    CHECK(theme["lightAccent"] == "#ABC123" && theme["darkAccent"] == "#123ABC");
    CHECK(input.seek(0) && input.readAll() == original);
    const auto xml = temp.filePath("Player.plist");
    QFile prefs(xml);
    CHECK(prefs.open(QIODevice::WriteOnly));
    prefs.write(R"(<plist version="1.0"><dict>
        <key>appearancePreferences</key><dict><key>skin</key><string>Graphite</string></dict>
        <key>themes</key><data>W10=</data>
        <key>playbackPreferences</key><dict><key>volume</key><real>57.0</real>
        <key>autoSkipIntros</key><true/><key>rememberVolume</key><false/></dict>
        <key>other</key><array><string>ignore</string></array></dict></plist>)");
    prefs.close();
    QSettings gtk(temp.filePath("gtk.ini"), QSettings::IniFormat);
    CHECK(importSwiftPreferences(xml, gtk, true));
    CHECK(gtk.value("volume").toInt() == 57 && gtk.value("segments/intro").toBool());
    CHECK(!gtk.value("playbackSettings/rememberVolume", true).toBool());
    CHECK(gtk.value("playbackSettings/appearance").toMap()["selected"] == 1);
    CHECK(prefs.open(QIODevice::WriteOnly));
    prefs.write("<plist><dict><key>playbackPreferences</key><dict>");
    prefs.close();
    CHECK(!importSwiftPreferences(xml, gtk, true));
    return 0;
}
