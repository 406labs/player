#pragma once
#include <QProcess>
#include <memory>
#include <sys/types.h>

class QSocketNotifier;

// The parts of QProcess that Player's media tools use, without its fork, which interrupts the sound.
// SpawnedProcess.h explains why. Names, signals and their order are QProcess's. The program gets no input.
class MediaProcess final : public QObject {
    Q_OBJECT
public:
    explicit MediaProcess(QObject *parent = nullptr);
    // Kills the program if it's still running.
    ~MediaProcess() override;

    static QString nullDevice() { return QProcess::nullDevice(); }
    // Only the null device is supported. Without it, errors are kept for readAllStandardError().
    void setStandardErrorFile(const QString &file);
    void start(const QString &program, const QStringList &arguments);
    void kill();
    // These also work in a thread without an event loop, and keep reading while they wait.
    bool waitForStarted(int msecs = 30000);
    bool waitForFinished(int msecs = 30000);

    QString program() const { return name; }
    QProcess::ProcessState state() const { return current; }
    int exitCode() const { return code; }
    QProcess::ExitStatus exitStatus() const { return status; }
    qint64 bytesAvailable() const { return output.data.size(); }
    QByteArray readAllStandardOutput() { return std::exchange(output.data, {}); }
    QByteArray readAllStandardError() { return std::exchange(errors.data, {}); }
signals:
    void readyReadStandardOutput();
    void errorOccurred(QProcess::ProcessError error);
    void finished(int exitCode, QProcess::ExitStatus exitStatus);
private:
    struct Channel {
        int file = -1;
        QByteArray data;
        std::unique_ptr<QSocketNotifier> notifier;
        // Reads what the pipe holds, up to a limit so that a fast program can't hold up the caller.
        bool read(qsizetype limit = 1 << 20);
        void close();
    };
    QString name;
    bool dropErrors = false;
    QProcess::ProcessState current = QProcess::NotRunning;
    QProcess::ExitStatus status = QProcess::NormalExit;
    int code = 0;
    pid_t pid = -1;
    // Counts starts, to notice that a signal's receiver started the next program.
    unsigned run = 0;
    Channel output, errors;
    // Becomes readable when the program has ended.
    Channel ending;
    void watch(Channel &channel, void (MediaProcess::*ready)());
    void readOutput();
    void readErrors();
    void failToStart();
    void end();
};
