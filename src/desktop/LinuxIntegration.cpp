#include "LinuxIntegration.h"
#include "Installation.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDirIterator>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>

namespace {
constexpr auto never = "appMenu/neverAsk";
constexpr auto nextOffer = "appMenu/nextOffer";
constexpr auto linked = "appMenu/linked";

// What Player last wrote to this file, so a copy the user changed is left alone.
QString record(const QString &path) { return "appMenu/files/" + QFileInfo(path).fileName(); }
QByteArray digest(const QByteArray &data) { return QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex(); }
bool present(const QString &path) { return QFileInfo::exists(path) || QFileInfo(path).isSymLink(); }

QByteArray contents(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

bool write(const QString &path, const QByteArray &data) {
    if (data.isEmpty()) return false;
    if (contents(path) == data) return true;
    QSaveFile file(path);
    return QDir().mkpath(QFileInfo(path).path()) && file.open(QIODevice::WriteOnly)
        && file.write(data) == data.size() && file.commit();
}

// Drop Player from the user's default apps. Other apps and everything else stay as they were.
bool forgetDefaults(const QString &path) {
    const auto original = contents(path);
    const auto entry = LinuxIntegration::desktopId().toUtf8() + ".desktop";
    if (!original.contains(entry)) return true;
    QByteArrayList kept;
    for (const auto &line : original.split('\n')) {
        const auto equals = line.indexOf('=');
        auto apps = line.mid(equals + 1).split(';');
        if (equals < 0 || !apps.removeAll(entry)) kept << line;
        else if (!apps.join().isEmpty()) kept << line.left(equals + 1) + apps.join(';');
    }
    return write(path, kept.join('\n'));
}

// Desktop entries unescape the value first, then Exec applies its own quoting.
QString escaped(QString value) { return value.replace('\\', "\\\\"); }
QString command(QString path) {
    static const QRegularExpression plain(R"(\A[\w/.+@:-]+\z)");
    if (!plain.match(path).hasMatch()) {
        static const QRegularExpression special(R"((["`$\\]))");
        path = escaped('"' + path.replace(special, R"(\\1)").replace('%', "%%") + '"');
    }
    return path;
}
}

QString LinuxIntegration::desktopId() { return QStringLiteral(PLAYER_DESKTOP_ID); }

LinuxIntegration::Locations LinuxIntegration::userLocations() {
    const auto bin = QCoreApplication::applicationDirPath();
    auto system = QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation);
    const auto data = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    system.removeAll(data);
    return {appImageFile(bin), QDir::cleanPath(bin + "/../share/player"), data, system,
        QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/mimeapps.list", appImageUnpacked()};
}

bool LinuxIntegration::ours() const {
    return contents(launcher()).contains("\nTryExec=" + escaped(link()).toUtf8() + "\n");
}

bool LinuxIntegration::packaged() const {
    for (const auto &dir : where.system)
        if (QFileInfo::exists(dir + "/applications/" + desktopId() + ".desktop")) return true;
    return false;
}

bool LinuxIntegration::available() const {
    // GLib looks for the program before it expands %%, so it can't run a path with a percent sign.
    static const QRegularExpression unsupported(R"([%\x00-\x1f])");
    return !where.image.isEmpty() && !packaged() && !unsupported.match(link()).hasMatch()
        && (!present(launcher()) || ours());
}

bool LinuxIntegration::installed() const {
    return available() && ours() && QFileInfo(link()).symLinkTarget() == where.image;
}

bool LinuxIntegration::leftover() const { return packaged() && ours(); }

bool LinuxIntegration::unchanged(const QString &path) const {
    const auto written = QSettings().value(record(path)).toByteArray();
    return !written.isEmpty() && written == digest(contents(path));
}

// Keeps a file that the user made or changed.
bool LinuxIntegration::put(const QString &path, const QByteArray &data) {
    if (present(path) && !unchanged(path)) return true;
    if (!write(path, data)) return false;
    QSettings().setValue(record(path), digest(data));
    return true;
}

// Delete the icon and the Files extension, unless the user made or changed them.
bool LinuxIntegration::discard() {
    bool ok = true;
    if (unchanged(icon())) ok = QFile::remove(icon());
    // Both AppImages share the Files extension. The last launcher to go removes it.
    const auto other = desktopId() == "player" ? "/applications/player-dev.desktop" : "/applications/player.desktop";
    if (!present(where.data + other) && unchanged(extension())) {
        ok = QFile::remove(extension()) && ok;
        // Files compiles the extension when it loads it.
        QDirIterator compiled(QFileInfo(extension()).path() + "/__pycache__", {"player_emblem.*.pyc"}, QDir::Files);
        while (compiled.hasNext()) ok = QFile::remove(compiled.next()) && ok;
    }
    return ok;
}

// Gear Lever and AppImageLauncher write launchers under their own names.
bool LinuxIntegration::listedElsewhere() const {
    QDirIterator files(where.data + "/applications", {"*.desktop"}, QDir::Files);
    while (files.hasNext())
        if (contents(files.next()).contains(where.image.toUtf8())) return true;
    return false;
}

bool LinuxIntegration::offered() const {
    if (!available() || ours()) return false;
    const QSettings settings;
    return !settings.value(never).toBool() && settings.value(nextOffer).toLongLong() <= QDateTime::currentSecsSinceEpoch()
        && !listedElsewhere();
}

void LinuxIntegration::ensure() {
    if (leftover() && !QFileInfo::exists(link()) && unchanged(launcher())) remove();
    if (available() && ours() && (installed() || !QFileInfo::exists(link()))) install();
}

bool LinuxIntegration::install() {
    if (!available()) return false;
    auto entry = QString::fromUtf8(contents(where.resources + "/" + desktopId() + ".desktop"));
    const QString original = "\nExec=player %f\n";
    if (!entry.contains(original)) return false;
    entry.replace(original, "\nExec=" + command(link()) + (where.unpacked ? " --appimage-extract-and-run" : "")
        + " %f\nTryExec=" + escaped(link()) + "\n");
    const bool update = ours();
    const QFileInfo previous(link());
    const auto target = previous.symLinkTarget();
    bool ok = previous.isSymLink() && target == where.image;
    if (!ok) {
        // Without the launcher, only replace a link that Player made or that leads nowhere.
        const bool replace = update || !previous.exists() || target == QSettings().value(linked).toString();
        ok = QDir().mkpath(previous.path()) && (!previous.isSymLink() || (replace && QFile::remove(link())))
            && QFile::link(where.image, link());
    }
    if (ok) QSettings().setValue(linked, where.image);
    ok = ok && put(icon(), contents(where.resources + "/player.png"))
        && put(extension(), contents(where.resources + "/player_emblem.py"))
        && put(launcher(), entry.toUtf8());
    if (!ok && !update) discard();
    // Optional. It lists Player under Open with for the types in its launcher.
    const auto database = QStandardPaths::findExecutable("update-desktop-database");
    if (ok && !database.isEmpty()) QProcess::startDetached(database, {"-q", QFileInfo(launcher()).path()});
    emit changed();
    return ok;
}

bool LinuxIntegration::remove() {
    if (!leftover() && (!available() || !ours())) return false;
    // The user asked for this, so it also removes a launcher they changed.
    bool ok = QFile::remove(launcher());
    if (QFileInfo(link()).isSymLink()) ok = QFile::remove(link()) && ok;
    QDir().rmdir(QFileInfo(link()).path());
    ok = discard() && ok;
    // A package uses the same launcher name, so its defaults carry over.
    if (!packaged()) ok = forgetDefaults(where.defaults) && ok;
    dismiss(true);
    return ok;
}

void LinuxIntegration::dismiss(bool permanently) {
    if (permanently) QSettings().setValue(never, true);
    else QSettings().setValue(nextOffer, QDateTime::currentDateTimeUtc().addDays(14).toSecsSinceEpoch());
    emit changed();
}
