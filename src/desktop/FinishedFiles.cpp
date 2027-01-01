#include "FinishedFiles.h"
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QSaveFile>
#include <QThread>
#include <QUuid>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <fcntl.h>
#include <io.h>
#include <cstring>
#include <string>
#include <vector>
#endif

namespace FinishedFiles {
#ifdef Q_OS_WIN
namespace {
// As Qt does it, so that long paths work too. With this prefix Windows takes a name literally, so a dot or space at its
// end has to go first. Nobody would find the file otherwise.
std::wstring native(const QString &path) {
    const auto given = QDir::toNativeSeparators(path).toStdWString();
    std::wstring full(GetFullPathNameW(given.c_str(), 0, nullptr, nullptr), L'\0');
    full.resize(GetFullPathNameW(given.c_str(), DWORD(full.size()), full.data(), nullptr));
    if (full.rfind(L"\\\\?\\", 0) == 0 || full.rfind(L"\\\\.\\", 0) == 0) return full;
    return full.rfind(L"\\\\", 0) == 0 ? L"\\\\?\\UNC" + full.substr(1) : L"\\\\?\\" + full;
}

DWORD opening(const QString &path, DWORD access) {
    const auto handle = CreateFileW(native(path).c_str(), access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                    OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return GetLastError();
    CloseHandle(handle);
    return ERROR_SUCCESS;
}

// Whether Player certainly lacks this right, whoever has the file open. Windows checks rights first. A file that is
// being deleted denies everything, and that passes.
bool forbidden(const QString &path, DWORD access) {
    return opening(path, access) == ERROR_ACCESS_DENIED && opening(path, FILE_READ_ATTRIBUTES) == ERROR_SUCCESS;
}

// What a failed change means. Windows also says "access denied" when a file to replace is open, or one in a folder to
// rename. So that counts as open, unless a right is missing.
template<typename Forbidden>
Outcome reason(DWORD error, Forbidden forbidden) {
    switch (error) {
    case ERROR_ALREADY_EXISTS:
    case ERROR_FILE_EXISTS:
        return Outcome::Taken;
    case ERROR_SHARING_VIOLATION:
    case ERROR_LOCK_VIOLATION:
    case ERROR_USER_MAPPED_FILE:
        return Outcome::Held;
    case ERROR_ACCESS_DENIED:
        return forbidden() ? Outcome::Failed : Outcome::Held;
    default:
        return Outcome::Failed;
    }
}
}

NewFile::NewFile(const QString &folder)
    : made(QDir(folder).filePath(".player-" + QUuid::createUuid().toString(QUuid::Id128))) {}

NewFile::~NewFile() {
    // It's closed once it has its name.
    if (!isOpen()) return;
    close();
    QFile::remove(made);
}

bool NewFile::create() {
    // Shared with nobody. Giving it another name needs the right to delete it.
    const auto handle = CreateFileW(native(made).c_str(), GENERIC_READ | GENERIC_WRITE | DELETE, 0, nullptr, CREATE_NEW,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return false;
    const int file = _open_osfhandle(reinterpret_cast<intptr_t>(handle), _O_BINARY);
    if (file < 0) CloseHandle(handle);
    else if (open(file, ReadWrite, AutoCloseHandle)) return true;
    else _close(file);
    QFile::remove(made);
    return false;
}

Outcome NewFile::place(const QString &path) {
    if (!isOpen() || !flush()) return Outcome::Failed;
    const auto name = native(path);
    std::vector<char> data(sizeof(FILE_RENAME_INFO) + name.size() * sizeof(wchar_t));
    auto *info = reinterpret_cast<FILE_RENAME_INFO *>(data.data());
    info->FileNameLength = DWORD(name.size() * sizeof(wchar_t));
    std::memcpy(info->FileName, name.data(), info->FileNameLength);
    if (!SetFileInformationByHandle(reinterpret_cast<HANDLE>(_get_osfhandle(handle())), FileRenameInfo, info, DWORD(data.size())))
        return reason(GetLastError(), [] { return true; });
    close();
    return Outcome::Done;
}

Outcome renameFolder(const QString &from, const QString &to) {
    if (MoveFileW(native(from).c_str(), native(to).c_str())) return Outcome::Done;
    return reason(GetLastError(), [&] {
        return forbidden(from, DELETE) || forbidden(QFileInfo(to).absolutePath(), FILE_ADD_SUBDIRECTORY);
    });
}

Outcome remove(const QString &path) {
    if (DeleteFileW(native(path).c_str())) return Outcome::Done;
    const auto error = GetLastError();
    return error == ERROR_FILE_NOT_FOUND ? Outcome::Done : reason(error, [&] { return forbidden(path, DELETE); });
}
#else
// Here an open file can be renamed, replaced and deleted, so nothing is ever held.
NewFile::NewFile(const QString &folder) : QTemporaryFile(QDir(folder).filePath(".player-XXXXXX")) {}
NewFile::~NewFile() = default;

// Linux may use an unnamed inode. Give it a name while open so a
// collision can be retried on Qt versions that close it on rename.
bool NewFile::create() { return open() && !fileName().isEmpty(); }

Outcome NewFile::place(const QString &path) {
    if (isOpen() && !flush()) return Outcome::Failed;
    close();
    if (rename(path)) {
        setAutoRemove(false);
        return Outcome::Done;
    }
    const QFileInfo other(path);
    return other.exists() || other.isSymLink() ? Outcome::Taken : Outcome::Failed;
}

Outcome renameFolder(const QString &from, const QString &to) {
    if (QDir().rename(from, to)) return Outcome::Done;
    return QFileInfo::exists(to) ? Outcome::Taken : Outcome::Failed;
}

Outcome remove(const QString &path) {
    return QFile::remove(path) || !QFileInfo::exists(path) ? Outcome::Done : Outcome::Failed;
}
#endif

Outcome replace(const QString &path, const QByteArray &data) {
    // On Windows QSaveFile keeps other programs out of the new file too, so only the older one can be open.
    QSaveFile file(path);
    if (!file.open(QFile::WriteOnly) || file.write(data) != data.size() || !file.flush()) return Outcome::Failed;
    if (file.commit()) return Outcome::Done;
#ifdef Q_OS_WIN
    if (!forbidden(path, DELETE)) return Outcome::Held;
#endif
    return Outcome::Failed;
}

Outcome persist(const std::function<Outcome()> &change, const std::function<bool()> &wanted) {
    QElapsedTimer clock;
    clock.start();
    for (int pause = 10;; pause = qMin(pause * 2, 250)) {
        const auto outcome = change();
        if (outcome != Outcome::Held || clock.elapsed() >= patience) return outcome;
        QThread::msleep(pause);
        if (wanted && !wanted()) return Outcome::Failed;
    }
}
}
