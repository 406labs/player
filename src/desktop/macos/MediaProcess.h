#pragma once
#include <QProcess>
#include <QSocketNotifier>
#include <memory>
#include <sys/types.h>

// The parts of QProcess that Player's media tools use, without its fork, which interrupts the sound.
// SpawnedProcess.h explains why. Names, signals and their order are QProcess's.
class MediaProcess : public QObject {
    Q_OBJECT
public:
    explicit MediaProcess(QObject *parent = nullptr);
    // Kills the program if it's still running.
    ~MediaProcess() override;

    static QString nullDevice() { return QProcess::nullDevice(); }
    void setWorkingDirectory(const QString &path) { folder = path; }
    // These replace the file. Without one, output and errors are kept to be read here.
    void setStandardOutputFile(const QString &file) { outputFile = file; }
    void setStandardErrorFile(const QString &file) { errorFile = file; }
    // Unlike with QProcess, the program gets no input unless the mode is ReadWrite.
    void start(const QString &program, const QStringList &arguments, QIODevice::OpenMode mode = QIODevice::ReadOnly);
    void write(const QByteArray &data);
    // The program sees the end of its input once it has read everything written so far.
    void closeWriteChannel();
    void kill();
    // These also work in a thread without an event loop, and keep reading while they wait.
    bool waitForStarted(int msecs = 30000);
    bool waitForFinished(int msecs = 30000);

    QString program() const { return name; }
    qint64 processId() const { return pid > 0 ? pid : 0; }
    QProcess::ProcessState state() const { return current; }
    int exitCode() const { return code; }
    QProcess::ExitStatus exitStatus() const { return status; }
    qint64 bytesAvailable() const { return output.data.size(); }
    bool canReadLine() const { return output.data.contains('\n'); }
    QByteArray readLine();
    QByteArray readAllStandardOutput() { return std::exchange(output.data, {}); }
    QByteArray readAllStandardError() { return std::exchange(errors.data, {}); }
signals:
    void readyReadStandardOutput();
    void readyReadStandardError();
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
    QString name, folder, outputFile, errorFile;
    QProcess::ProcessState current = QProcess::NotRunning;
    QProcess::ExitStatus status = QProcess::NormalExit;
    int code = 0;
    pid_t pid = -1;
    // Counts starts, to notice that a signal's receiver started the next program.
    unsigned run = 0;
    Channel output, errors;
    // Holds what the program has yet to take.
    Channel input;
    bool inputEnds = false;
    // Becomes readable when the program has ended.
    Channel ending;
    void watch(Channel &channel, void (MediaProcess::*ready)(), QSocketNotifier::Type type = QSocketNotifier::Read);
    void close();
    void writeInput();
    void readOutput();
    void readErrors();
    void failToStart();
    void end();
};
