#include "FinishedFiles.h"
#include "OtherPrograms.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QProcess>
#include <QSaveFile>
#include <QTemporaryDir>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#else
#include <unistd.h>
#endif

#define CHECK(test) do { if (!(test)) { qCritical("Failure at %d: %s", __LINE__, #test); return 1; } } while (0)

using FinishedFiles::Outcome;

namespace {
bool write(const QString &path, const QByteArray &data) {
    QFile file(path);
    return file.open(QFile::WriteOnly) && file.write(data) == data.size();
}

QByteArray contents(const QString &path) {
    QFile file(path);
    return file.open(QFile::ReadOnly) ? file.readAll() : QByteArray();
}

// The change fails while another program has the file open, and gets through once that program is done with it.
template<typename Change>
bool outlasts(const QString &path, Change change) {
    OpenElsewhere other(path, 300);
    if (!other) return false;
    if (!openFilesAreHeld) return change() == Outcome::Done;
    return change() == Outcome::Held && FinishedFiles::persist(change) == Outcome::Done;
}
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir dir;
    CHECK(dir.isValid());
    const auto files = [&] { return QDir(dir.path()).entryList(QDir::Files | QDir::Hidden).size(); };

    // A change is tried again only while another program is the reason, and only as long as it's wanted.
    int tries = 0;
    const auto after = [&](int count, Outcome outcome) {
        tries = 0;
        return [&tries, count, outcome] { return ++tries > count ? outcome : Outcome::Held; };
    };
    QElapsedTimer clock;
    clock.start();
    CHECK(FinishedFiles::persist(after(0, Outcome::Done)) == Outcome::Done && tries == 1);
    CHECK(FinishedFiles::persist(after(0, Outcome::Taken)) == Outcome::Taken && tries == 1);
    CHECK(FinishedFiles::persist(after(0, Outcome::Failed)) == Outcome::Failed && tries == 1);
    CHECK(FinishedFiles::persist(after(3, Outcome::Done)) == Outcome::Done && tries == 4);
    CHECK(FinishedFiles::persist(after(1, Outcome::Failed)) == Outcome::Failed && tries == 2);
    CHECK(FinishedFiles::persist(after(100, Outcome::Done), [&] { return tries < 3; }) == Outcome::Failed && tries == 3);
    CHECK(clock.elapsed() < FinishedFiles::patience);
    FinishedFiles::patience = 100;
    CHECK(FinishedFiles::persist(after(10000, Outcome::Done)) == Outcome::Held && tries > 1);
    FinishedFiles::patience = 30000;

    // A new file gets a free name, and is gone if it doesn't.
    const auto first = dir.filePath("first"), second = dir.filePath("second");
    CHECK(write(first, "other"));
    {
        FinishedFiles::NewFile file(dir.path());
        CHECK(file.create() && file.write("new") == 3 && file.pos() == 3 && file.flush() && file.size() == 3 && files() == 2);
        CHECK(file.place(first) == Outcome::Taken && contents(first) == "other");
        CHECK(file.place(dir.filePath("missing/file")) == Outcome::Failed);
        CHECK(file.place(second) == Outcome::Done && contents(second) == "new" && files() == 2);
    }
    CHECK(contents(second) == "new");
    {
        FinishedFiles::NewFile file(dir.path());
        CHECK(file.create() && file.write("new") == 3 && files() == 3);
    }
    CHECK(files() == 2);
    CHECK(!FinishedFiles::NewFile(dir.filePath("missing")).create());
    {
        // Even if another program tries to open every file before it has its name.
        QTemporaryDir watched;
        FileScanner scanner(watched.path());
        for (int i = 0; i < 20; ++i) {
            FinishedFiles::NewFile file(watched.path());
            scanner.look();
            const int before = scanner.tries;
            CHECK(file.create() && file.write("new") == 3);
            scanner.look();
            CHECK(scanner.tries > before && file.place(watched.filePath(QString::number(i))) == Outcome::Done);
        }
    }

    // Windows drops a dot at the end of a name. Everyone else has to find the file all the same.
    {
        QTemporaryDir dots;
        const auto file = dots.filePath("file."), folder = dots.filePath("folder."), moved = dots.filePath("moved.");
        FinishedFiles::NewFile made(dots.path());
        CHECK(made.create() && made.write("new") == 3 && made.place(file) == Outcome::Done && contents(file) == "new");
        CHECK(QDir().mkpath(folder) && FinishedFiles::renameFolder(folder, moved) == Outcome::Done);
        CHECK(QFileInfo(moved).isDir() && !QFileInfo::exists(folder));
        CHECK(FinishedFiles::replace(file, "newer") == Outcome::Done && contents(file) == "newer");
        CHECK(FinishedFiles::remove(file) == Outcome::Done && !QFileInfo::exists(file) && dots.remove());
    }

    // An open file keeps its folder, its name and its contents on Windows, until the other program closes it.
    const auto folder = dir.filePath("folder"), renamed = dir.filePath("renamed");
    CHECK(QDir().mkpath(folder) && write(folder + "/file", "clip"));
    CHECK(outlasts(folder + "/file", [&] { return FinishedFiles::renameFolder(folder, renamed); }));
    CHECK(!QFileInfo::exists(folder) && contents(renamed + "/file") == "clip");
    CHECK(QDir().mkpath(folder) && FinishedFiles::renameFolder(folder, renamed) == Outcome::Taken && QFileInfo::exists(folder));
    CHECK(FinishedFiles::renameFolder(dir.filePath("missing"), dir.filePath("other")) == Outcome::Failed);
    CHECK(outlasts(second, [&] { return FinishedFiles::replace(second, "newer"); }) && contents(second) == "newer");
    CHECK(outlasts(second, [&] { return FinishedFiles::remove(second); }) && !QFileInfo::exists(second));
    CHECK(FinishedFiles::remove(second) == Outcome::Done);
    CHECK(FinishedFiles::replace(second, "new") == Outcome::Done && contents(second) == "new" && files() == 2);

    // What waiting can't change is known at once.
    CHECK(FinishedFiles::replace(dir.filePath("missing/file"), "new") == Outcome::Failed);
    CHECK(FinishedFiles::replace(renamed, "new") == Outcome::Failed);
    const auto locked = [&] {
        const bool refused = QFile::setPermissions(second, QFile::ReadOwner) && FinishedFiles::replace(second, "newer") == Outcome::Failed;
        return QFile::setPermissions(second, QFile::ReadOwner | QFile::WriteOwner) && refused && contents(second) == "new";
    };
#ifdef Q_OS_WIN
    CHECK(locked());
    // Windows names an open file as the reason only if it's the one to delete. Otherwise it denies the access.
    const auto native = [](const QString &path) { return QDir::toNativeSeparators(path).toStdWString(); };
    const auto inside = renamed + "/file";
    for (const DWORD share : {DWORD(FILE_SHARE_READ), DWORD(FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE)}) {
        const auto open = CreateFileW(native(inside).c_str(), GENERIC_READ, share, nullptr, OPEN_EXISTING, 0, nullptr);
        CHECK(open != INVALID_HANDLE_VALUE);
        CHECK(!MoveFileW(native(renamed).c_str(), native(dir.filePath("moved")).c_str()) && GetLastError() == ERROR_ACCESS_DENIED);
        CHECK(FinishedFiles::renameFolder(renamed, dir.filePath("moved")) == Outcome::Held);
        if (share == FILE_SHARE_READ) {
            CHECK(!DeleteFileW(native(inside).c_str()) && GetLastError() == ERROR_SHARING_VIOLATION);
            CHECK(!MoveFileExW(native(second).c_str(), native(inside).c_str(), MOVEFILE_REPLACE_EXISTING) && GetLastError() == ERROR_ACCESS_DENIED);
            CHECK(FinishedFiles::replace(inside, "newer") == Outcome::Held);
        }
        CloseHandle(open);
    }
    // Nobody else can open what QSaveFile writes before it has its name, so replace() only waits for the older file.
    {
        QTemporaryDir watched;
        QSaveFile file(watched.filePath("file"));
        CHECK(file.open(QFile::WriteOnly) && file.write("new") == 3 && file.flush());
        const auto unfinished = QDir(watched.path()).entryList(QDir::Files | QDir::Hidden);
        CHECK(unfinished.size() == 1 && unfinished[0] != "file");
        const auto open = CreateFileW(native(watched.filePath(unfinished[0])).c_str(), GENERIC_READ,
                                      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
        CHECK(open == INVALID_HANDLE_VALUE && GetLastError() == ERROR_SHARING_VIOLATION && file.commit());
    }
    // A shell for administrators can let its programs ignore every permission.
    HANDLE token = nullptr;
    CHECK(OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &token) && AdjustTokenPrivileges(token, TRUE, nullptr, 0, nullptr, nullptr));
    CloseHandle(token);
    const auto permit = [](const QStringList &arguments) { return QProcess::execute("icacls", arguments) == 0; };
    const auto place = QDir::toNativeSeparators(dir.filePath("place")), everyone = QString("*S-1-1-0");
    CHECK(QDir().mkpath(dir.filePath("place/folder")) && permit({place, "/deny", everyone + ":(AD)"}));
    const auto denied = FinishedFiles::renameFolder(dir.filePath("place/folder"), dir.filePath("place/renamed"));
    CHECK(permit({place, "/remove:d", everyone}) && denied == Outcome::Failed);
#else
    // Nothing is locked for root.
    if (geteuid() != 0) {
        CHECK(locked());
        CHECK(QDir().mkpath(dir.filePath("place/folder")) && QFile::setPermissions(dir.filePath("place"), QFile::ReadOwner | QFile::ExeOwner));
        const auto denied = FinishedFiles::renameFolder(dir.filePath("place/folder"), dir.filePath("place/renamed"));
        CHECK(QFile::setPermissions(dir.filePath("place"), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner) && denied == Outcome::Failed);
    }
#endif
    return 0;
}
