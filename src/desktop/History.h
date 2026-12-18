#pragma once
#include <QDir>
#include <QCache>
#include <QQuickImageProvider>
#include <QThreadPool>
#include <QTimer>
#include <QObject>
#include <QVariant>
#include <functional>

class HistoryStills final : public QQuickAsyncImageProvider {
public:
    HistoryStills() { pool.setMaxThreadCount(1); }
    static QString url(const QString &path, double seconds);
    // ffmpeg arguments that write one JPEG still of the first video stream, or cover art, to stdout.
    static QStringList arguments(const QString &path, double seconds);
    QQuickImageResponse *requestImageResponse(const QString &id, const QSize &) override;
private:
    // The serial pool owns all cache access and drains before their destruction.
    QCache<QString, QImage> frames{12 * 1024 * 1024};
    QCache<QString, bool> failures{256};
    QThreadPool pool;
};

// Recent files are a disposable index. PlaybackStore owns the independent resume records.
class History final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList groups READ groups NOTIFY changed)
    Q_PROPERTY(QString removedName READ removedName NOTIFY removalChanged)
    Q_PROPERTY(QString folderName READ folderName NOTIFY folderChanged)
    Q_PROPERTY(QVariantMap records READ records NOTIFY folderChanged)
    Q_PROPERTY(QString folderStatus MEMBER status NOTIFY folderChanged)
public:
    History();
    static bool supportsMedia(const QFileInfo &info);
    static QStringList folderFiles(const QDir &directory);
    QStringList playbackFiles(const QFileInfo &current, QStringList files, bool audio) const;
    void opened(const QString &path, double duration, int bookmarkCount, const QString &chapter,
                bool audio, const QString &trackTitle, const QString &artist);
    void updateProgress(const QString &path, double position, double duration, int bookmarkCount = 0,
                        const QString &chapter = {});
    QVariantList groups() const;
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
    Q_INVOKABLE bool reveal(const QString &folder) const;
    // May return true before the file manager answers. revealFailed() follows if nothing opened.
    Q_INVOKABLE bool revealFile(const QString &path);
    Q_INVOKABLE bool matches(const QString &text, const QString &query) const;
    Q_INVOKABLE QVariantMap progress(double position, double duration) const;
signals:
    void changed();
    void removalChanged();
    void folderChanged();
    void revealFailed();
private:
    void persist();
    void removeMatching(const QString &name, const std::function<bool(const QVariantMap &)> &matches);
    void forgetRemoval();
    void scan(const QString &folder);
    QHash<QString, bool> folderTypes(const QString &folder, QStringList *bookmarked = nullptr) const;
    struct Section {
        QStringList files;
        bool expanded = false;
    };
    struct Folder {
        Section video, audio;
        QStringList finished;
        QVariantMap records;
        bool loading = true, readable = false;
        unsigned revision = 0;
    };
    QHash<QString, Folder> folders;
    bool scanUpdatePending = false;
    bool needsProgress = false;
    QVariantList entries;
    QList<QPair<int, QVariant>> removed;
    QString removalName;
    QTimer removalTimer;
    unsigned revision = 0, episodeRevision = 0;
    QString activeFolder, status;
    QVariantMap episodeRecords;
};
