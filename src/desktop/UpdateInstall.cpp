#include "UpdateInstall.h"
#include "Installation.h"
#include "Updates.h"
#include <QCoreApplication>
#include <QDir>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSysInfo>
#ifdef Q_OS_MACOS
#include <stdio.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace {
struct RunningImage { QString file, stamp; };
const RunningImage &runningImage() {
    static const RunningImage image = [] {
        const auto file = appImageFile(QCoreApplication::applicationDirPath());
        return RunningImage{file, file.isEmpty() ? QString() : fileStamp(file)};
    }();
    return image;
}

QString target() {
#ifdef Q_OS_MACOS
    return QDir::cleanPath(QCoreApplication::applicationDirPath() + "/../..");
#elif defined(Q_OS_LINUX)
    const auto &image = runningImage().file;
    return image.isEmpty() ? QCoreApplication::applicationDirPath() : image;
#else
    return QCoreApplication::applicationDirPath();
#endif
}
QString script(const QString &name) {
    QFile file(":/update/" + name);
    if (!file.open(QIODevice::ReadOnly)) return {};
    return QString::fromUtf8(file.readAll());
}

#ifdef Q_OS_MACOS
// The relauncher only opens a bundle if this process exchanged it successfully.
bool exchange(const QString &live, const QString &dir, const QString &bundle) {
    const auto old = QFile::encodeName(live);
    const auto next = QFile::encodeName(dir + "/" + bundle);
    const int fd = ::open(old.constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return false;
    struct stat info{};
    const bool locked = flock(fd, LOCK_EX | LOCK_NB) == 0 && lstat(next.constData(), &info) == 0;
    const auto helper = script("relaunch-mac.sh");
    const bool ok = locked && !helper.isEmpty() &&
        QProcess::startDetached("/bin/sh", {"-c", helper, "player-relaunch",
            QString::number(QCoreApplication::applicationPid()), live, dir, QString::number(info.st_ino), bundle}) &&
        renamex_np(old.constData(), next.constData(), RENAME_SWAP) == 0;
    close(fd);
    return ok;
}
#endif
}

void UpdateInstall::rememberImage() { runningImage(); }

QString UpdateInstall::directoryTemplate() {
#ifdef Q_OS_MACOS
    if (!target().endsWith(".app")) return QDir::tempPath() + "/player-qt-update-XXXXXX";
#endif
#ifdef Q_OS_WIN
    // The package installs itself, so its download stays out of the installed folders.
    if (currentInstallation(target()) != Installation::Portable) return QDir::tempPath() + "/player-qt-update-XXXXXX";
#endif
#if defined(Q_OS_MACOS) || defined(Q_OS_WIN)
    // Keep replacements and rollback copies on the same filesystem.
    return QFileInfo(target()).absolutePath() + "/.player-qt-update-XXXXXX";
#else
    // An AppImage is replaced by renaming, which needs the same filesystem.
    if (!runningImage().file.isEmpty())
        return QFileInfo(target()).absolutePath() + "/.player-qt-update-XXXXXX";
    return QDir::tempPath() + "/player-qt-update-XXXXXX";
#endif
}

void UpdateInstall::start(QObject *owner, QTemporaryDir &stage, const QString &archive,
                          const QtRelease &release, std::function<void(QString)> done) {
    const auto dir = stage.path();
    const auto live = target();
    const auto pid = QString::number(QCoreApplication::applicationPid());
    const auto digest = QString::fromLatin1(release.digest.toHex());
    auto *job = new QProcess(owner);
    job->setWorkingDirectory(dir);
#ifdef Q_OS_WIN
    wchar_t system[MAX_PATH];
    const auto length = GetSystemDirectoryW(system, MAX_PATH);
    const bool package = currentInstallation(live) == Installation::User;
    if (!package && currentInstallation(live) != Installation::Portable) {
        job->deleteLater();
        done(QObject::tr("Your administrator installs updates for this copy of Player."));
        return;
    }
    const auto commands = script(package ? "windows-msi.ps1" : "windows.ps1");
    if (!length || length >= MAX_PATH || commands.isEmpty()) {
        job->deleteLater();
        done(QObject::tr("Couldn’t prepare the Windows installer."));
        return;
    }
    const auto program = QString::fromWCharArray(system) + "/WindowsPowerShell/v1.0/powershell.exe";
    // Use the built-in commands directly. Never interpolate paths or release data
    // into PowerShell code or load a writable script from the staging folder.
    const QStringList arguments{"-NoLogo", "-NoProfile", "-NonInteractive", "-Command", commands};
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("PLAYER_LIVE", QDir::toNativeSeparators(live));
    env.insert("PLAYER_ARCHIVE", QDir::toNativeSeparators(archive));
    env.insert("PLAYER_DIGEST", digest);
    env.insert("PLAYER_CURRENT", Updates::version());
    env.insert("PLAYER_NEXT", release.version);
    env.insert("PLAYER_PID", pid);
    env.insert("PLAYER_RESTART", "0");
    job->setProcessEnvironment(env);
    job->setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *args) {
        args->flags |= CREATE_NO_WINDOW;
    });
#else
    const QString program = "/bin/sh";
#ifdef Q_OS_MACOS
    const auto bundle = QStringLiteral("Player.app");
    const auto prepare = script("stage-mac.sh");
#else
    const bool image = release.package == Installation::AppImage;
    const auto prepare = script(image ? "install-appimage.sh" : "install-deb.sh");
    if (image && (!QFileInfo(live).isFile() || fileStamp(live) != runningImage().stamp)) {
        job->deleteLater();
        done(QObject::tr("The AppImage was moved or replaced. Quit Player, open it again and check for updates."));
        return;
    }
    auto environment = QProcessEnvironment::systemEnvironment();
    if (image && appImageUnpacked()) environment.insert("APPIMAGE_EXTRACT_AND_RUN", "1");
    job->setProcessEnvironment(environment);
#endif
    if (prepare.isEmpty()) { done(QObject::tr("The installer is missing. Reinstall Player.")); return; }
    QStringList arguments{"-c", prepare, "player-update", live, archive, digest,
                                Updates::version(), release.version, QSysInfo::buildCpuArchitecture()};
#ifdef Q_OS_MACOS
    arguments << bundle;
#else
    arguments << runningImage().stamp;
#endif
#endif
    QObject::connect(job, &QProcess::errorOccurred, owner, [=](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            job->deleteLater();
            done(QObject::tr("Couldn’t start the system installer."));
        }
    });
    QObject::connect(job, &QProcess::finished, owner, [=](int code, QProcess::ExitStatus status) {
        job->deleteLater();
        if (code || status != QProcess::NormalExit) {
            done(QObject::tr("Installation failed. Check the package, permissions and available disk space."));
            return;
        }
#ifdef Q_OS_MACOS
        const bool launched = exchange(live, dir, bundle);
#elif defined(Q_OS_WIN)
        auto restartEnv = job->processEnvironment();
        restartEnv.insert("PLAYER_RESTART", "1");
        job->setProcessEnvironment(restartEnv);
        const bool launched = job->startDetached();
#else
        QProcess relaunch;
        relaunch.setProgram("/bin/sh");
        relaunch.setArguments({"-c", "while kill -0 \"$1\" 2>/dev/null; do sleep 0.2; done; exec \"$2\"",
            "player-relaunch", pid, image ? live : "/usr/bin/player"});
        relaunch.setWorkingDirectory(QDir::homePath());
        relaunch.setProcessEnvironment(job->processEnvironment());
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
        // The AppImage stays mounted while any process holds its runtime's pipe open.
        relaunch.setUnixProcessParameters(QProcess::UnixProcessFlag::CloseFileDescriptors);
#endif
        const bool launched = relaunch.startDetached();
        QFile::remove(archive);
        QDir().rmdir(dir);
#endif
        done(launched ? QString() : QObject::tr("Couldn’t restart Player. Reopen it and check for updates again."));
    });
    job->start(program, arguments);
}
