#pragma once

#include <QDir>
#include <QFileInfo>
#include <QString>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <shlobj.h>
#endif

// How this copy of Player reached the disk. Only Windows has an installer package;
// every other platform reports Portable and keeps its own updater.
enum class Installation { Portable, User, Machine };

// The Windows Installer package puts this file beside player-qt.exe. The portable ZIP never has it.
inline constexpr const char *installedMarker = "PlayerQt.installed";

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

inline Installation currentInstallation(const QString &applicationDir) {
    return installation(applicationDir, userProgramsFolder());
}
