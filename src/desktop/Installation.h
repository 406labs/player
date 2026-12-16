#pragma once

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QString>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <shlobj.h>
#endif

// How this copy of Player reached the disk. User and Machine are the Windows Installer
// package, and AppImage is the Linux one. Everything else reports Portable.
enum class Installation { Portable, User, Machine, AppImage };

// The Windows Installer package puts this file beside player.exe. The portable ZIP never has it.
inline constexpr const char *installedMarker = "Player.installed";

// A per-user package installs under the user's Programs folder; anywhere else it is per-machine.
inline Installation installation(const QString &applicationDir, const QString &userPrograms) {
    if (!QFileInfo(QDir(applicationDir).filePath(installedMarker)).isFile()) return Installation::Portable;
    const auto dir = QDir::cleanPath(QFileInfo(applicationDir).absoluteFilePath());
    const auto root = QDir::cleanPath(QFileInfo(userPrograms).absoluteFilePath());
    const bool inside = !userPrograms.isEmpty() && dir.startsWith(root + "/", Qt::CaseInsensitive);
    return inside ? Installation::User : Installation::Machine;
}

// FOLDERID_UserProgramFiles, normally %LOCALAPPDATA%\Programs, or empty elsewhere.
inline QString userProgramsFolder() {
#ifdef Q_OS_WIN
    PWSTR path = nullptr;
    QString result;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_UserProgramFiles, KF_FLAG_DONT_VERIFY, nullptr, &path)))
        result = QDir::fromNativeSeparators(QString::fromWCharArray(path));
    CoTaskMemFree(path);
    return result;
#else
    return {};
#endif
}

// The .AppImage file this copy runs from, or empty. Its runtime sets both variables, and
// programs started from another AppImage inherit them, so Player must be inside that mount.
inline QString appImageFile(const QString &applicationDir) {
#ifdef Q_OS_LINUX
    const auto mount = QFileInfo(qEnvironmentVariable("APPDIR")).canonicalFilePath();
    const QFileInfo image(qEnvironmentVariable("APPIMAGE"));
    if (!mount.isEmpty() && image.isFile()
            && QFileInfo(applicationDir).canonicalFilePath().startsWith(mount + "/")) return image.canonicalFilePath();
#else
    Q_UNUSED(applicationDir);
#endif
    return {};
}

// Without FUSE, the runtime unpacks the AppImage here instead of mounting it. The next launch
// must ask for that again.
inline bool appImageUnpacked() {
    return QFileInfo(qEnvironmentVariable("APPDIR")).fileName().startsWith("appimage_extracted_");
}

// Tells a file apart from another at the same path. Matches stat -c %s:%Y.
inline QString fileStamp(const QString &path) {
    const QFileInfo file(path);
    return QString("%1:%2").arg(file.size()).arg(file.lastModified().toSecsSinceEpoch());
}

inline Installation currentInstallation(const QString &applicationDir) {
    if (!appImageFile(applicationDir).isEmpty()) return Installation::AppImage;
    return installation(applicationDir, userProgramsFolder());
}
