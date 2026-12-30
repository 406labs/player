#pragma once

#include "ProgressComments.h"
#include <QObject>
#include <QThreadPool>
#include <QTimer>
#include <atomic>
#include <memory>
class Playback;

class FinderTracking final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool supported MEMBER supported CONSTANT)
    Q_PROPERTY(bool offered READ offered CONSTANT)
    Q_PROPERTY(bool tags MEMBER tags NOTIFY tagsChanged)
    Q_PROPERTY(int color MEMBER color NOTIFY tagsChanged)
    Q_PROPERTY(bool comments MEMBER comments NOTIFY commentsChanged)
    Q_PROPERTY(QString warning MEMBER warning NOTIFY warningChanged)
public:
    FinderTracking(Playback &player, bool headless);
    ~FinderTracking() override;
    // Whether Settings shows the page: macOS, and Linux where the file manager shows tags.
    static bool offered();
signals:
    void tagsChanged();
    void commentsChanged();
    void warningChanged();
private:
    void mark();
    void report(bool tagError, QString message, bool overlay = true);
    Playback &player;
    bool tags = false, comments = false, supported = false;
    int color = 4;
    QString warning, tagWarning, commentWarning;
    std::atomic_uint tagGeneration{0};
    std::unique_ptr<ProgressComments> progress;
    // Refreshes Dolphin's last-seen view after a tag moves (Linux only).
    QTimer refresh;
    int refreshes = 0;
    QThreadPool queue;
};
