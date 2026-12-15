#include "DefaultPlayer.h"
#include <QCoreApplication>
#include <QFile>
#include <QProcess>
#include <QStandardPaths>
#include <QtConcurrentRun>

namespace {
std::optional<QString> xdg(const QString &program, const QStringList &arguments) {
    QProcess process;
    process.start(program, arguments);
    if (!process.waitForFinished(3000) || process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
        return std::nullopt;
    return QString::fromUtf8(process.readAllStandardOutput()).trimmed();
}
}

DefaultPlayer::System DefaultPlayer::platform(Kind kind) {
    if (QCoreApplication::applicationFilePath() != "/usr/bin/player") return {};
    return xdgSystem(kind, QStandardPaths::findExecutable("xdg-mime"), "/usr/share/applications/player.desktop");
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
    return {kind, types, [program](const QString &type) -> std::optional<bool> {
        const auto app = xdg(program, {"query", "default", type});
        if (!app) return std::nullopt;
        return *app == "player.desktop";
    }, [program](const QStringList &missing, Completion done) {
        QtConcurrent::run([program, missing] {
            return xdg(program, QStringList{"default", "player.desktop"} + missing).has_value();
        }).then(qApp, std::move(done));
    }};
}
