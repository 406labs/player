#pragma once
#include <QFile>
#include <QTemporaryDir>

// A temporary folder for one job, such as creating subtitles or exporting a clip. A crash leaves
// it on disk, so Player notes where it is, and the next start removes it.
//
// The note stays locked while the job runs, so a folder is abandoned once its note can be locked.
// Player never searches for folders. One without a note stays, because versions up to 1.11.0
// don't write any and may be using it.
class JobFolder final : public QTemporaryDir {
public:
    // Where the notes are. Nothing is noted or removed until it's set.
    inline static QString notes;
    // Removes the folders that crashed copies of Player left. It can take long, as a clip may be
    // on a slow drive.
    static void removeAbandoned();

    explicit JobFolder(const QString &pattern);
    ~JobFolder();
    // Leaves the folder to another program. After a crash it stays.
    void forget();

private:
    QFile note;
    QString notePath;
};
