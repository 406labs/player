#include "DefaultPlayer.h"
#include "WindowsIntegration.h"
#include <QCoreApplication>
#include <QDesktopServices>
#include <QFileInfo>
#include <QUrl>

DefaultPlayer::System DefaultPlayer::platform(Kind kind) {
    const WindowsIntegration registration(WindowsIntegration::userLocations());
    if (!QFileInfo(QCoreApplication::applicationDirPath() + "/Player.version").isFile()
            || registration.settingsUrl().isEmpty()) return {};
    const auto types = kind == Kind::Audio ? WindowsIntegration::audioDefaults() : WindowsIntegration::videoDefaults();
    return {kind, types, [registration](const QString &extension) {
        return registration.chosenFor(extension);
    }, [registration](const QStringList &, Completion done) {
        const auto url = registration.settingsUrl();
        done(!url.isEmpty() && QDesktopServices::openUrl(QUrl(url)));
    }};
}
