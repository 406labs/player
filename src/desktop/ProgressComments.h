#pragma once

#include <QList>
#include <QMutex>
#include <QObject>
#include <QThreadPool>
#include <functional>

// Writes how much of a video was watched into its comment in the file manager, one file at a time.
// The settings list what isn't written yet. If Player ends before that, the next start writes it.
class ProgressComments final : public QObject {
    Q_OBJECT
public:
    struct Result {
        bool ok = false;
        // Player may not write comments, so it doesn't try again until they're turned on again.
        bool denied = false;
    };
    // Runs in another thread and may take long.
    using Write = std::function<Result(const QString &path, int percent)>;
    ProgressComments(Write write, bool enabled);
    ~ProgressComments() override;
    void setEnabled(bool enabled);
    // Only the newest percentage of a file is written, so a slow file manager can't build a backlog.
    void add(const QString &path, int percent);
signals:
    void written(ProgressComments::Result result);
private:
    struct Entry {
        QString path;
        int percent = 0;
        // From an earlier start. The file may be gone, or on a drive that is.
        bool old = false, away = false;
    };
    void start();
    void work();
    void note() const;
    qsizetype find(const QString &path) const;
    const Write write;
    // For everything below. Nobody holds it while a comment is being written.
    QMutex mutex;
    QList<Entry> entries;
    Entry last;
    bool enabled, denied = false, working = false;
    unsigned generation = 0;
    QThreadPool queue;
};
