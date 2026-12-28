#include "JobFolder.h"
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QUuid>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <fcntl.h>
#include <io.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace {
// Opens a note and locks it until it's closed. Fails if another program has it. The system ends the
// lock with the program, also after a crash, and the programs Player starts don't get it.
bool openLocked(QFile &note, const QString &path, bool create) {
#ifdef Q_OS_WIN
    const auto name = QDir::toNativeSeparators(path).toStdWString();
    const auto handle = CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE | DELETE, 0, nullptr,
                                    create ? CREATE_NEW : OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return false;
    const int file = _open_osfhandle(reinterpret_cast<intptr_t>(handle), _O_BINARY);
    if (file < 0) {
        CloseHandle(handle);
        return false;
    }
#else
    const int file = open(QFile::encodeName(path).constData(),
                          O_RDWR | O_CLOEXEC | O_NOFOLLOW | (create ? O_CREAT | O_EXCL : 0), 0600);
    if (file < 0) return false;
    // Its owner may have deleted it since it was opened here.
    if (flock(file, LOCK_EX | LOCK_NB) != 0 || !QFileInfo::exists(path)) {
        close(file);
        return false;
    }
#endif
    return note.open(file, QFile::ReadWrite, QFile::AutoCloseHandle);
}

// Deletes a note before its lock ends, so no other Player can take it for an abandoned one.
void discard(QFile &note, const QString &path) {
#ifdef Q_OS_WIN
    FILE_DISPOSITION_INFO closing{TRUE};
    SetFileInformationByHandle(reinterpret_cast<HANDLE>(_get_osfhandle(note.handle())), FileDispositionInfo,
                               &closing, sizeof closing);
#else
    QFile::remove(path);
#endif
    note.close();
}

// Anyone can put a link or a folder of their own into a shared temporary folder.
bool ownFolder(const QString &path) {
#ifdef Q_OS_WIN
    const QFileInfo info(path);
    return info.isDir() && !info.isSymLink() && !info.isJunction();
#else
    struct stat info{};
    return lstat(QFile::encodeName(path).constData(), &info) == 0 && S_ISDIR(info.st_mode) && info.st_uid == geteuid();
#endif
}

// False if the next start should try again.
bool removeFolder(const QString &path) {
    const QFileInfo folder(path);
    // Its drive may not be connected.
    if (!folder.dir().exists()) return false;
    if (!ownFolder(path)) return true;
    // Jobs only put files here. A folder in it isn't Player's, so both stay. So does a file that a
    // program Player had started still uses on Windows.
    const QDir dir(path);
    for (const auto &file : dir.entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot))
        QFile::remove(dir.filePath(file));
    return QDir().rmdir(path);
}
}

JobFolder::JobFolder(const QString &pattern) : QTemporaryDir(pattern) {
    if (!isValid() || notes.isEmpty() || !QDir().mkpath(notes)) return;
    notePath = QDir(notes).filePath(QUuid::createUuid().toString(QUuid::WithoutBraces));
    const auto folder = QFileInfo(path()).absoluteFilePath().toUtf8();
    if (openLocked(note, notePath, true) && note.write(folder) == folder.size() && note.flush()) return;
    // The job works without a note too.
    note.close();
    QFile::remove(notePath);
}

JobFolder::~JobFolder() {
    if (autoRemove()) remove();
    // If something in it couldn't be deleted, the next start tries again.
    if (!autoRemove() || !QFileInfo::exists(path())) forget();
}

void JobFolder::forget() {
    if (note.isOpen()) discard(note, notePath);
}

void JobFolder::removeAbandoned() {
    // Player may quit in the meantime, so this works on its own copy.
    const auto folder = notes;
    if (folder.isEmpty()) return;
    const QRegularExpression job(R"(/\.?player-[a-z-]+-[A-Za-z0-9]{6}\z)");
    for (const auto &entry : QDir(folder).entryList(QDir::Files)) {
        const auto path = QDir(folder).filePath(entry);
        QFile note;
        if (!openLocked(note, path, false)) continue;
        const auto noted = QString::fromUtf8(note.readAll());
        // Another Player may have just made this note, and not written the folder into it yet.
        if (QDir::isAbsolutePath(noted) && job.match(noted).hasMatch() && removeFolder(noted)) discard(note, path);
    }
}
