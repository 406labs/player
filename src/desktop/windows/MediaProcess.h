#pragma once
#include <QElapsedTimer>
#include <QProcess>
#include <QTimer>

// QProcess, except that a program has ended once it has given its exit code.
//
// When a program ends, Windows first stops its other threads and then lets each library clean up. A library that waits
// for something a stopped thread had begun then waits forever, and the program never goes away. That happened to ffprobe
// in one of Windows' own libraries. Its output and exit code are complete by then, so it's ended with that same code and
// counts like any other. One that hasn't given a code yet may still have something to say and is left alone.
//
// On macOS and Linux, the code comes only once the program is gone, so there is nothing to do.
class MediaProcess : public QProcess {
    Q_OBJECT
public:
    explicit MediaProcess(QObject *parent = nullptr);
    ~MediaProcess() override;
    // Takes the place of QProcess's, for threads that wait for their program without an event loop.
    bool waitForFinished(int msecs = 30000);
private:
    QTimer look;
    // Since the exit code was first seen.
    QElapsedTimer over;
    void endIfOver();
};
