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
    const bool dev = app.arguments().at(3) == "dev";
    const QString id = dev ? "player-dev" : "player";
    const auto entryPath = "/applications/" + id + ".desktop";
    const auto launcher = data + entryPath, link = data + "/" + id + "/player";
    const auto icon = data + "/icons/hicolor/512x512/apps/" + id + ".png";
    const auto extension = data + "/nautilus-python/extensions/player_emblem.py";
    const auto resources = dir.filePath("resources");
    CHECK(put(image, "image") && put(resources + "/player.png", "icon") && put(resources + "/player_emblem.py", "emblem"));
    // The launcher this build installs: the checked-in one, renamed only in a build made from source.
    const auto shipped = get(app.arguments().at(2)), checkedIn = get(source + "/player.desktop");
    CHECK(LinuxIntegration::desktopId() == id && QFileInfo(app.arguments().at(2)).fileName() == id + ".desktop");
    auto expectedEntry = checkedIn;
    if (dev) expectedEntry.replace("\nName=Player\n", "\nName=Player Dev\n").replace("\nIcon=player\n", "\nIcon=player-dev\n");
    CHECK(shipped == expectedEntry && put(resources + "/" + id + ".desktop", shipped));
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
    const LinuxIntegration::Locations other_places{moved, resources, data, {system}, defaults};
    LinuxIntegration other(other_places);
    other.ensure();
    CHECK(!other.installed() && !other.offered() && menu.installed());
    CHECK(QFile::remove(image));
    other.ensure();
    CHECK(other.installed() && QFileInfo(link).symLinkTarget() == moved && get(launcher) == entry);

    const auto compiled = QFileInfo(extension).path() + "/__pycache__/player_emblem.cpython-314.pyc";
    const auto desktop = id.toUtf8() + ".desktop";
    const QByteArray otherEntry = dev ? "player.desktop" : "player-dev.desktop";
    CHECK(put(compiled, "compiled") && put(defaults, "[Default Applications]\nvideo/mp4=" + desktop + "\n"
        "audio/mpeg=" + desktop + ";" + otherEntry + ";\ntext/html=player.desktop.other\n\n[Added Associations]\nvideo/mp4=" + desktop + ";\n"));
    CHECK(other.remove() && !other.installed() && !other.offered());
    CHECK(!QFileInfo::exists(compiled) && get(defaults) == "[Default Applications]\naudio/mpeg=" + otherEntry + ";\n"
        "text/html=player.desktop.other\n\n[Added Associations]\n");
    for (const auto &path : {launcher, icon, extension, link, QFileInfo(link).path()})
        CHECK(!QFileInfo::exists(path) && !QFileInfo(path).isSymLink());
    CHECK(QFileInfo(moved).isFile());

    // The two AppImages share one Files extension, but own different launchers and icons.
    const auto sibling = data + "/applications/" + QString::fromUtf8(otherEntry);
    CHECK(put(sibling, "sibling") && other.install() && other.remove());
    CHECK(get(sibling) == "sibling" && get(extension) == "newer" && !QFileInfo::exists(icon));
    CHECK(QFile::remove(sibling) && QFile::remove(extension));

    // Files the user made or changed stay, both on later launches and after removal.
    settings.clear();
    CHECK(put(icon, "my icon") && put(extension, "emblem") && QDir().mkpath(QFileInfo(link).path()));
    const auto personal = dir.filePath("my-player");
    CHECK(put(personal, "mine") && QFile::link(personal, link));
    CHECK(!other.install() && QFileInfo(link).symLinkTarget() == personal && !QFileInfo::exists(launcher));
    CHECK(QFile::remove(link) && other.install() && get(icon) == "my icon");
    const auto edited = get(launcher) + "X-Mine=1\n";
    CHECK(put(launcher, edited) && put(resources + "/player.png", "icon 2"));
    other.ensure();
    CHECK(get(launcher) == edited && get(icon) == "my icon");
    CHECK(other.remove() && !QFileInfo::exists(launcher) && get(icon) == "my icon" && get(extension) == "emblem");
    CHECK(QFile::remove(icon) && QFile::remove(extension) && get(personal) == "mine");
    // Deleting only the launcher by hand doesn't block adding it again from another copy.
    CHECK(put(image, "image") && menu.install() && QFile::remove(launcher) && other.install() && other.installed());

    // Without FUSE, the launcher asks the runtime to unpack. The next mounted launch drops that.
    auto unpacked = other_places;
    unpacked.unpacked = true;
    LinuxIntegration fuseless(unpacked);
    fuseless.ensure();
    CHECK(get(launcher).contains(("\nExec=" + link + " --appimage-extract-and-run %f\n").toUtf8()));
    other.ensure();
    CHECK(get(launcher) == entry);

    // Installing the DEB later leaves a launcher that outranks it. Either copy can remove it.
    LinuxIntegration deb({{}, resources, data, {system}, defaults});
    const QByteArray chosen = "[Default Applications]\nvideo/mp4=" + desktop + "\n";
    CHECK(!other.leftover() && put(system + entryPath, "package") && put(defaults, chosen));
    CHECK(other.leftover() && deb.leftover() && !deb.available() && !other.offered());
    deb.ensure();
    CHECK(get(launcher) == entry && deb.remove() && !deb.leftover());
    CHECK(!QFileInfo::exists(launcher) && !QFileInfo(link).isSymLink() && !QFileInfo::exists(icon) && get(defaults) == chosen);
    // It goes away by itself once the AppImage is deleted.
    CHECK(QFile::remove(system + entryPath) && other.install());
    CHECK(put(system + entryPath, "package") && QFile::rename(moved, moved + ".away"));
    // A launcher the user changed waits for them to remove it.
    CHECK(put(launcher, entry + "X-Mine=1\n"));
    deb.ensure();
    CHECK(get(launcher) == entry + "X-Mine=1\n" && deb.leftover() && put(launcher, entry));
    deb.ensure();
    CHECK(!QFileInfo::exists(launcher) && !QFileInfo(link).isSymLink());
    CHECK(QFile::rename(moved + ".away", moved) && QFile::remove(system + entryPath));

    // Other tools' launchers, a package and the user's own launcher all come first.
    settings.clear();
    CHECK(other.offered() && put(data + "/applications/gearlever_player.desktop", "Exec=" + moved.toUtf8() + "\n"));
    CHECK(!other.offered() && other.available());
    CHECK(put(launcher, "[Desktop Entry]\nExec=mine\n"));
    CHECK(!other.available() && !other.install() && !other.remove() && get(launcher).contains("mine"));
    CHECK(QFile::remove(launcher) && put(system + entryPath, "package"));
    CHECK(!other.available() && !other.install());
    CHECK(QFile::remove(system + entryPath));

    // A home folder with unusual characters still makes a valid launcher.
    const auto odd = dir.filePath("my $home\\");
    LinuxIntegration quoted({moved, resources, odd, {system}, defaults});
    CHECK(quoted.install() && quoted.installed());
    auto expected = dir.filePath("my ") + R"(\\$home\\\\/)" + id + "/player";
    CHECK(get(odd + entryPath).contains(("\nExec=\"" + expected + "\" %f\n").toUtf8()));

    // GLib can't start a program whose path has a percent sign, so Player doesn't offer to add one.
    LinuxIntegration percent({moved, resources, dir.filePath("100%"), {system}, defaults});
    CHECK(!percent.available() && !percent.offered() && !percent.install() && !QFileInfo::exists(dir.filePath("100%")));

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
    // A damaged preview is drawn again.
    const auto whole = get(thumbnail);
    CHECK(put(thumbnail, whole.left(whole.indexOf("IDAT"))));
    draw();
    CHECK(get(thumbnail) == whole);
    // A link in the cache is replaced, and the file it leads to stays as it was.
    const auto unrelated = dir.filePath("unrelated");
    CHECK(put(unrelated, "keep") && QFile::remove(thumbnail) && QFile::link(unrelated, thumbnail));
    draw();
    CHECK(get(unrelated) == "keep" && !QFileInfo(thumbnail).isSymLink() && get(thumbnail) == whole);
    return 0;
}
