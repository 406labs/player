#pragma once
// Stand-ins for other programs that open Player's files, such as virus scanners and the Windows search.
#include <QDirIterator>
#include <QFile>
#include <QSemaphore>
#include <QThread>
#include <atomic>
#include <map>
#include <memory>
#include <thread>
#ifdef Q_OS_WIN
constexpr bool openFilesAreHeld = true;
#else
constexpr bool openFilesAreHeld = false;
#endif

// Has one file open from now on, for this many milliseconds, or as long as it exists.
class OpenElsewhere {
public:
    explicit OpenElsewhere(const QString &path, int duration = -1)
        : file(path), opened(file.open(QFile::ReadOnly)), closer([this, duration] {
            (void)done.tryAcquire(1, duration);
            file.close();
        }) {}
    ~OpenElsewhere() {
        done.release();
        closer.join();
    }
    explicit operator bool() const { return opened; }

private:
    QFile file;
    const bool opened;
    QSemaphore done;
    std::thread closer;
};

// Opens every file in a folder as soon as it's there, and keeps it open.
class FileScanner {
public:
    explicit FileScanner(const QString &folder) : thread([this, folder] {
        std::map<QString, std::unique_ptr<QFile>> files;
        while (!done) {
            QDirIterator every(folder, QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
            while (every.hasNext()) {
                auto &file = files[every.next()];
                if (file) continue;
                file = std::make_unique<QFile>(every.filePath());
                if (!file->open(QFile::ReadOnly)) file.reset();
                ++tries;
            }
            ++rounds;
            QThread::yieldCurrentThread();
        }
    }) {}
    ~FileScanner() {
        done = true;
        thread.join();
    }
    // Waits until it has tried to open every file that's there now.
    void look() const {
        // The round it's in may have begun before the newest file was there.
        for (const int enough = rounds + 2; rounds < enough;) QThread::yieldCurrentThread();
    }
    // How often it has tried to open one.
    std::atomic_int tries = 0;

private:
    std::atomic_int rounds = 0;
    std::atomic_bool done = false;
    std::thread thread;
};
