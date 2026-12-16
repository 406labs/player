#include "AudioPreviews.h"
#include "../LinuxIntegration.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QSettings>
#include <QTemporaryDir>
#include <QtEndian>

#define CHECK(test) do { if (!(test)) { qCritical() << __LINE__ << #test; return 1; } } while (false)

static bool put(const QString &path, const QByteArray &data) {
    QFile file(path);
    return QDir().mkpath(QFileInfo(path).path()) && file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}
static QByteArray get(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// Two seconds of a square wave, with no artwork.
static QByteArray wav() {
    QByteArray samples;
    for (int i = 0; i < 16000; ++i) samples += char(i / 20 % 2 ? 40 : 216);
    const auto number = [](quint32 value) {
        value = qToLittleEndian(value);
        return QByteArray(reinterpret_cast<const char *>(&value), 4);
    };
    return "RIFF" + number(36 + samples.size()) + "WAVEfmt " + number(16) + QByteArray("\1\0\1\0", 4)
        + number(8000) + number(8000) + QByteArray("\1\0\10\0", 4) + "data" + number(samples.size()) + samples;
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    app.setOrganizationName("PlayerIntegrationTests");
    const QString source = app.arguments().at(1);
    QTemporaryDir dir;
    CHECK(dir.isValid());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.filePath("settings"));
    QSettings settings;

    const auto image = dir.filePath("Player (1).AppImage"), data = dir.filePath("home/share"), system = dir.filePath("usr/share");
    const auto launcher = data + "/applications/player.desktop", link = data + "/player/player";
    const auto icon = data + "/icons/hicolor/512x512/apps/player.png";
    const auto extension = data + "/nautilus-python/extensions/player_emblem.py";
    const auto resources = dir.filePath("resources");
    CHECK(put(image, "image") && put(resources + "/player.png", "icon") && put(resources + "/player_emblem.py", "emblem"));
    CHECK(QFile::copy(source + "/player.desktop", resources + "/player.desktop"));
    const auto defaults = dir.filePath("config/mimeapps.list");
    const LinuxIntegration::Locations here{image, resources, data, {system}, defaults};

    LinuxIntegration source_build({});
    source_build.ensure();
    CHECK(!source_build.available() && !source_build.offered() && !source_build.install() && !source_build.remove());

    LinuxIntegration menu(here);
    menu.ensure();
    CHECK(menu.available() && menu.offered() && !menu.installed() && !QFileInfo::exists(data));
    menu.dismiss(false);
    CHECK(!menu.offered());
    settings.setValue("appMenu/nextOffer", 0);
    CHECK(menu.offered() && menu.install());
    CHECK(menu.installed() && !menu.offered() && get(icon) == "icon" && get(extension) == "emblem");
    CHECK(QFileInfo(link).symLinkTarget() == image);
    const auto entry = get(launcher);
    CHECK(entry.contains(("\nExec=" + link + " %f\nTryExec=" + link + "\n").toUtf8()) && !entry.contains("Exec=player"));
    CHECK(entry.contains("\nMimeType=video/mp4;"));

    // An update changes the packaged files. The next launch refreshes the copies.
    CHECK(put(resources + "/player_emblem.py", "newer"));
    menu.ensure();
    CHECK(get(extension) == "newer" && get(launcher) == entry);
    // Follow a moved file, but leave another working copy registered.
    const auto moved = dir.filePath("Apps/Player.AppImage");
    CHECK(put(moved, "image"));
    LinuxIntegration other({moved, resources, data, {system}, defaults});
    other.ensure();
    CHECK(!other.installed() && !other.offered() && menu.installed());
    CHECK(QFile::remove(image));
    other.ensure();
    CHECK(other.installed() && QFileInfo(link).symLinkTarget() == moved && get(launcher) == entry);

    const auto compiled = QFileInfo(extension).path() + "/__pycache__/player_emblem.cpython-314.pyc";
    CHECK(put(compiled, "compiled") && put(defaults, "[Default Applications]\nvideo/mp4=player.desktop\n"
        "audio/mpeg=player.desktop;other.desktop;\ntext/html=player.desktop.other\n\n[Added Associations]\nvideo/mp4=player.desktop;\n"));
    CHECK(other.remove() && !other.installed() && !other.offered());
    CHECK(!QFileInfo::exists(compiled) && get(defaults) == "[Default Applications]\naudio/mpeg=other.desktop;\n"
        "text/html=player.desktop.other\n\n[Added Associations]\n");
    for (const auto &path : {launcher, icon, extension, link, QFileInfo(link).path()})
        CHECK(!QFileInfo::exists(path) && !QFileInfo(path).isSymLink());
    CHECK(QFileInfo(moved).isFile());

    // Other tools' launchers, a package and the user's own launcher all come first.
    settings.clear();
    CHECK(other.offered() && put(data + "/applications/gearlever_player.desktop", "Exec=" + moved.toUtf8() + "\n"));
    CHECK(!other.offered() && other.available());
    CHECK(put(launcher, "[Desktop Entry]\nExec=mine\n"));
    CHECK(!other.available() && !other.install() && !other.remove() && get(launcher).contains("mine"));
    CHECK(QFile::remove(launcher) && put(system + "/applications/player.desktop", "package"));
    CHECK(!other.available() && !other.install());
    CHECK(QFile::remove(system + "/applications/player.desktop"));

    // A home folder with unusual characters still makes a valid launcher.
    const auto odd = dir.filePath("my $home 100%\\");
    LinuxIntegration quoted({moved, resources, odd, {system}, defaults});
    CHECK(quoted.install() && quoted.installed());
    auto expected = dir.filePath("my ") + R"(\\$home 100%%\\\\/player/player)";
    CHECK(get(odd + "/applications/player.desktop").contains(("\nExec=\"" + expected + "\" %f\n").toUtf8()));

    // Values from g_filename_to_uri.
    CHECK(AudioPreviews::uri("/M/a b;c&d=e(f)'g'!#1%[x]~é.mp3") == "file:///M/a%20b%3Bc&d=e(f)'g'!%231%25%5Bx%5D~%C3%A9.mp3");
    const auto music = dir.filePath("Music"), track = music + "/Track 1.wav", cache = dir.filePath("cache");
    CHECK(put(track, wav()) && put(music + "/notes.txt", "text") && put(music + "/broken.mp3", "broken"));
    const auto thumbnail = cache + "/thumbnails/large/"
        + QCryptographicHash::hash(AudioPreviews::uri(track), QCryptographicHash::Md5).toHex() + ".png";
    const auto draw = [&] { AudioPreviews previews(cache); previews.add(music); previews.wait(); };
    draw();
    const auto png = get(thumbnail);
    CHECK(png.startsWith("\x89PNG") && png.contains("tEXtThumb::URI" + QByteArray(1, '\0') + AudioPreviews::uri(track)));
    const auto stamp = [&] { return QImage(thumbnail).text("Thumb::MTime").toLongLong(); };
    CHECK(!QImage(thumbnail).isNull() && stamp() == QFileInfo(track).lastModified().toSecsSinceEpoch());
    CHECK(QDir(cache + "/thumbnails/large").entryList(QDir::Files).size() == 1);
    CHECK(QFile::permissions(thumbnail).testFlag(QFile::ReadOwner) && !QFile::permissions(thumbnail).testFlag(QFile::ReadOther));
    // Keep a current preview, whoever made it, and replace one from before the track changed.
    CHECK(QFile::rename(thumbnail, cache + "/kept") && QDir().mkpath(cache + "/thumbnails/normal"));
    const auto normal = cache + "/thumbnails/normal/" + QFileInfo(thumbnail).fileName();
    CHECK(QFile::copy(cache + "/kept", normal));
    draw();
    CHECK(!QFileInfo::exists(thumbnail));
    QFile changed(track);
    CHECK(changed.open(QIODevice::ReadWrite) && changed.setFileTime(QDateTime::currentDateTime().addSecs(-5000), QFile::FileModificationTime));
    changed.close();
    draw();
    CHECK(QFileInfo::exists(thumbnail) && stamp() == QFileInfo(track).lastModified().toSecsSinceEpoch());
    return 0;
}
