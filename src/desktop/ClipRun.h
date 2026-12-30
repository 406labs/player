#pragma once
#include "ClipFormat.h"
#include "ClipWatch.h"
#include "DriveQuestion.h"
#include "JobFolder.h"
#include <QThread>
#include <functional>
#include <memory>

// A clip's folder is where the clip will be, which can be a drive that stops answering, so it's deleted in another thread.
struct RemoveClipFolder {
    void operator()(JobFolder *folder) const {
        const auto *app = QCoreApplication::instance();
        if (app && QThread::currentThread() == app->thread()) DriveQuestion::hand([folder] { delete folder; });
        else delete folder;
    }
};
using ClipFolder = std::unique_ptr<JobFolder, RemoveClipFolder>;

// Makes one clip with FFmpeg, in a hidden folder where the clip will be. Every clip has its own folder and every FFmpeg
// its own process, so an old FFmpeg that takes its time to end can't hold up the next clip or write into it.
class ClipRun final : public QObject {
    Q_OBJECT
public:
    // Gets what went wrong, or the folder with the files.
    using Done = std::function<void(const QString &error, ClipFolder folder)>;
    explicit ClipRun(Done done);
    ~ClipRun() override;
    bool running() const { return bool(folder); }
    void start(const ClipFormat &format, ClipFolder where);
    // Ends at once. The folder goes when FFmpeg has ended.
    void cancel();
signals:
    void progressed(double progress);
private:
    const Done done;
    ClipFormat clip;
    ClipFolder folder;
    MediaProcess *process = nullptr;
    ClipWatch watch;
    // The encoder check only prints text. FFmpeg may have hung there once, and the export can do without it.
    QTimer checkLimit;
    QByteArray log;
    // Two short checks can come before the export itself.
    enum { CheckEncoder, CheckKeyframe, Export } phase = Export;
    // The runs after the current one. Sound takes about a tenth of the time when a picture follows.
    QList<QStringList> runs;
    static constexpr double soundShare = .1;
    double finished = 0, progress = 0;
    void run(const QStringList &arguments);
    void read();
    // Goes on to the next step, with what the last one printed.
    void next(bool success);
    void end(const QString &error);
};
