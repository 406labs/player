#include "LinuxIntegration.h"
#include "Installation.h"
#include <QCoreApplication>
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
    if (!original.contains("player.desktop")) return true;
    QByteArrayList kept;
    for (const auto &line : original.split('\n')) {
        const auto equals = line.indexOf('=');
        auto apps = line.mid(equals + 1).split(';');
        if (equals < 0 || !apps.removeAll("player.desktop")) kept << line;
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

LinuxIntegration::Locations LinuxIntegration::userLocations() {
    const auto bin = QCoreApplication::applicationDirPath();
    auto system = QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation);
    const auto data = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    system.removeAll(data);
    return {appImageFile(bin), QDir::cleanPath(bin + "/../share/player"), data, system,
        QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/mimeapps.list"};
}

bool LinuxIntegration::ours() const {
    return contents(launcher()).contains("\nTryExec=" + escaped(link()).toUtf8() + "\n");
}

bool LinuxIntegration::available() const {
    if (where.image.isEmpty() || (QFileInfo::exists(launcher()) && !ours())) return false;
    for (const auto &dir : where.system)
        if (QFileInfo::exists(dir + "/applications/player.desktop")) return false;
    return true;
}

bool LinuxIntegration::installed() const {
    return available() && ours() && QFileInfo(link()).symLinkTarget() == where.image;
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
    if (available() && ours() && (installed() || !QFileInfo::exists(link()))) install();
}

bool LinuxIntegration::install() {
    if (!available()) return false;
    auto entry = QString::fromUtf8(contents(where.resources + "/player.desktop"));
    const QString original = "\nExec=player %f\n";
    if (!entry.contains(original)) return false;
    entry.replace(original, "\nExec=" + command(link()) + " %f\nTryExec=" + escaped(link()) + "\n");
    bool ok = installed();
    if (!ok) {
        const QFileInfo previous(link());
        ok = QDir().mkpath(previous.path()) && (!previous.isSymLink() || QFile::remove(link()))
            && QFile::link(where.image, link());
    }
    ok = ok && write(icon(), contents(where.resources + "/player.png"))
        && write(extension(), contents(where.resources + "/player_emblem.py"))
        && write(launcher(), entry.toUtf8());
    // Optional. It lists Player under Open with for the types in its launcher.
    const auto database = QStandardPaths::findExecutable("update-desktop-database");
    if (ok && !database.isEmpty()) QProcess::startDetached(database, {"-q", QFileInfo(launcher()).path()});
    emit changed();
    return ok;
}

bool LinuxIntegration::remove() {
    if (!available() || !ours()) return false;
    bool ok = true;
    for (const auto &path : {launcher(), extension(), icon(), link()})
        if (QFileInfo::exists(path) || QFileInfo(path).isSymLink()) ok = QFile::remove(path) && ok;
    QDir().rmdir(QFileInfo(link()).path());
    // Files compiles the extension when it loads it.
    QDirIterator compiled(QFileInfo(extension()).path() + "/__pycache__", {"player_emblem.*.pyc"}, QDir::Files);
    while (compiled.hasNext()) ok = QFile::remove(compiled.next()) && ok;
    ok = forgetDefaults(where.defaults) && ok;
    dismiss(true);
    return ok;
}

void LinuxIntegration::dismiss(bool permanently) {
    if (permanently) QSettings().setValue(never, true);
    else QSettings().setValue(nextOffer, QDateTime::currentDateTimeUtc().addDays(14).toSecsSinceEpoch());
    emit changed();
}
