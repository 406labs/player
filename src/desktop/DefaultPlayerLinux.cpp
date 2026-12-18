#include "DefaultPlayer.h"
#include "LinuxIntegration.h"
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>
#include <QtConcurrentRun>

namespace {
void syncAudioThumbnails() {
    // dpkg replaces the extension on disk, but an open Files window still runs
    // the old copy. Do the per-user setup on Player's first launch as well.
    QProcess::startDetached("/usr/bin/python3", {"-IB", "/usr/share/nautilus-python/extensions/player_emblem.py"});
}

std::optional<QString> xdg(const QString &program, const QStringList &arguments) {
    QProcess process;
    process.start(program, arguments);
    if (!process.waitForFinished(3000) || process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
        return std::nullopt;
    return QString::fromUtf8(process.readAllStandardOutput()).trimmed();
}
}

DefaultPlayer::System DefaultPlayer::platform(Kind kind) {
    const auto tool = QStandardPaths::findExecutable("xdg-mime");
    const auto places = LinuxIntegration::userLocations();
    if (LinuxIntegration(places).available()) {
        auto system = xdgSystem(kind, tool, places.resources + "/" + LinuxIntegration::desktopId() + ".desktop");
        // The desktop only accepts a default that is in the app menu.
        system.request = [places, request = system.request](const QStringList &missing, Completion done) {
            if (LinuxIntegration(places).install()) request(missing, std::move(done));
            else done(false);
        };
        return tool.isEmpty() ? System{} : system;
    }
    if (QCoreApplication::applicationFilePath() != "/usr/bin/player") return {};
    if (kind == Kind::Audio) syncAudioThumbnails();
    return xdgSystem(kind, tool, "/usr/share/applications/" + LinuxIntegration::desktopId() + ".desktop");
}

DefaultPlayer::System DefaultPlayer::xdgSystem(Kind kind, const QString &program, const QString &desktopFile) {
    QFile desktop(desktopFile);
    if (program.isEmpty() || !desktop.open(QIODevice::ReadOnly)) return {};
    QStringList types;
    const auto prefix = kind == Kind::Audio ? "audio/" : "video/";
    while (!desktop.atEnd()) {
        const auto line = QString::fromUtf8(desktop.readLine()).trimmed();
        if (!line.startsWith("MimeType=")) continue;
        for (const auto &type : line.mid(9).split(';'))
            if (type.startsWith(prefix)) types << type;
        break;
    }
    const auto entry = QFileInfo(desktopFile).fileName();
    return {kind, types, [program, entry](const QString &type) -> std::optional<bool> {
        const auto app = xdg(program, {"query", "default", type});
        if (!app) return std::nullopt;
        return *app == entry;
    }, [program, kind, entry](const QStringList &missing, Completion done) {
        QtConcurrent::run([program, missing, entry] {
            return xdg(program, QStringList{"default", entry} + missing).has_value();
        }).then(qApp, [kind, done = std::move(done)](bool success) {
            if (success && kind == Kind::Audio && QCoreApplication::applicationFilePath() == "/usr/bin/player")
                syncAudioThumbnails();
            done(success);
        });
    }};
}
