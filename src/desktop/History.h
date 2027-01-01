#pragma once
#include <QDir>
#include <QFutureWatcher>
#include <QCache>
#include <QQuickImageProvider>
#include <QSet>
#include <QThreadPool>
#include <QTimer>
#include <QObject>
#include <QVariant>
#include "DriveQuestion.h"
#include "PlaybackStore.h"
#include "Volumes.h"
#include <atomic>
#include <functional>

class HistoryStills final : public QQuickAsyncImageProvider {
public:
    HistoryStills() { pool.setMaxThreadCount(1); }
    void shutdown() { closing = true; pool.waitForDone(); }
    static QString url(const QString &path, double seconds);
    // Where card stills are kept for files that are away, or empty.
    static QString folder();
    // ffmpeg arguments that write one JPEG still of the first video stream, or cover art, to stdout.
    static QStringList arguments(const QString &path, double seconds);
    QQuickImageResponse *requestImageResponse(const QString &id, const QSize &) override;
private:
    // The serial pool owns all cache access and drains before their destruction.
    QCache<QString, QImage> frames{12 * 1024 * 1024};
    QCache<QString, bool> failures{256};
    std::atomic_bool closing{false};
    QThreadPool pool;
};

// Recent files are a disposable index. PlaybackStore owns the independent resume records.
class History final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList groups READ groups NOTIFY changed)
    Q_PROPERTY(bool empty READ empty NOTIFY changed)
    // The video the Play/Pause key continues with. While it's gone, History notices when it comes back.
    Q_PROPERTY(QString followed MEMBER followed)
    Q_PROPERTY(QString removedName READ removedName NOTIFY removalChanged)
    Q_PROPERTY(QString folderName READ folderName NOTIFY folderChanged)
    Q_PROPERTY(QVariantMap records READ records NOTIFY folderChanged)
    Q_PROPERTY(QString folderStatus MEMBER status NOTIFY folderChanged)
public:
    History();
    static bool supportsMedia(const QFileInfo &info);
    // Fills links with the files that links among them lead to.
    static QStringList folderFiles(const QDir &directory, QHash<QString, QString> *links = nullptr);
    // The files without further names of the same one, so that an episode never follows itself. Of several names the
    // first counts, or the current one.
    static QStringList once(const QDir &directory, const QStringList &files, const QHash<QString, QString> &links, const QString &current);
    QStringList playbackFiles(const QFileInfo &current, QStringList files, bool audio) const;
    void opened(const QString &path, double duration, int bookmarkCount, const QString &chapter,
                bool audio, const QString &trackTitle, const QString &artist, const Volume &volume);
    // Finds the drive of a folder. That waits for the drive, so it's for another thread.
    std::function<Volume(const QString &)> volumeFinder() const { return volumeAt; }
    // Shows the episodes of a file's folder as they are, without counting the file as watched.
    void enter(const QString &path);
    void updateProgress(const QString &path, double position, double duration, int bookmarkCount = 0,
                        const QString &chapter = {});
    QVariantList groups() const;
    bool empty() const { return entries.isEmpty(); }
    // The entry of the video that was open last, or empty. Its file can be gone by now.
    QVariantMap lastVideo() const;
    // The files of all video entries.
    QStringList videos() const;
    // A file's entry, or empty.
    QVariantMap entry(const QString &path) const;
    QString removedName() const { return removalName; }
    QString folderName() const { return activeFolder.isEmpty() ? QString() : QDir(activeFolder).dirName(); }
    QVariantMap records() const { return episodeRecords; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void setNeedsProgress(bool enabled);
    Q_INVOKABLE void collapseAll();
    Q_INVOKABLE void refreshEpisodes(const QStringList &files);
    Q_INVOKABLE void expand(const QString &folder, bool audio, bool expanded);
    Q_INVOKABLE void removeFile(const QString &path);
    Q_INVOKABLE void removeFolder(const QString &folder, bool audio);
    Q_INVOKABLE void undoRemoval();
    Q_INVOKABLE void clear();
    Q_INVOKABLE void clearType(bool audio);
    // revealFailed() follows if nothing opened.
    Q_INVOKABLE void reveal(const QString &folder) { reveal(folder, [this] { emit revealFailed(); }); }
    void reveal(const QString &folder, const std::function<void()> &failed);
    Q_INVOKABLE void revealFile(const QString &path);
    Q_INVOKABLE bool matches(const QString &text, const QString &query) const;
    Q_INVOKABLE QVariantMap progress(double position, double duration) const;
    // Asks for the folder's new location and reattaches its History there.
    Q_INVOKABLE void locate(const QString &folder);
    // Looks at a folder again, such as after one of its files failed to open.
    void recheck(const QString &folder);
    // Whether a folder is being read or its card doesn't have the result yet, so nothing can continue there.
    bool loading(const QString &folder) const {
        return unannounced.contains(folder) || (folders.contains(folder) && folders[folder].loading);
    }
    // While History is on screen, notice drives being plugged in or unplugged.
    Q_INVOKABLE void setWatching(bool enabled);
    // Points History at a moved folder if that holds at least one of its files, and tells whether it does.
    void relocate(const QString &from, const QString &to, const std::function<void(bool)> &done);
    // Tests replace the mounted volumes. An empty source restores the system's.
    void setVolumes(std::function<QList<Volume>()> source = {});
signals:
    void changed();
    void removalChanged();
    void folderChanged();
    void revealFailed();
    void relocateFailed(const QString &folder, const QString &file);
private:
    void persist();
    void removeMatching(const QString &name, const std::function<bool(const QVariantMap &)> &matches);
    void forgetRemoval();
    void move(const QString &from, const QString &to, const QVariantMap &volume, const QHash<QString, PlaybackRecord> &records);
    void scan(const QString &folder);
    // Lets the cards hear of a folder that has been read.
    void announce(const QString &folder);
    void watchMounts();
    void pollMounts();
    QString missing() const;
    QHash<QString, bool> folderTypes(const QString &folder, QStringList *bookmarked = nullptr) const;
    struct Section {
        QStringList files;
        bool expanded = false;
    };
    struct Folder {
        Section video, audio;
        QHash<QString, QString> links;
        QStringList finished;
        QVariantMap records;
        bool loading = true, readable = false;
        Whereabouts::State place = Whereabouts::Present;
        QString volumeName, movedTo;
        unsigned revision = 0;
    };
    QHash<QString, Folder> folders;
    // Folders that have been read, until the cards hear of it.
    QSet<QString> unannounced;
    bool needsProgress = false;
    QVariantList entries;
    QList<QPair<int, QVariant>> removed;
    QString removalName;
    QTimer removalTimer, mountTimer;
    QString mounts;
    // The drives, and which file is back.
    struct Poll { QString mounts, returned; };
    QFutureWatcher<Poll> *mountPoll = nullptr;
    DriveQuestion revealing;
    DriveQuestions relocating;
    QString followed, returned;
    int quietPolls = 0;
    bool watching = false;
    std::function<QList<Volume>()> volumes = mountedVolumes;
    std::function<QString()> mountState = mountSignature;
    std::function<Volume(const QString &)> volumeAt = volumeOf;
    unsigned revision = 0, episodeRevision = 0;
    QString activeFolder, status;
    QVariantMap episodeRecords;
};
