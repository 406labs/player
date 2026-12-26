#include "MediaProcess.h"
#include "SpawnedProcess.h"
#include <QAbstractEventDispatcher>
#include <QDeadlineTimer>
#include <QPointer>
#include <QSocketNotifier>
#include <QStandardPaths>
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <limits>
#include <poll.h>
#include <sys/event.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

bool MediaProcess::Channel::read(qsizetype limit) {
    const auto before = data.size();
    char part[65536];
    while (file >= 0 && data.size() - before < limit) {
        const auto size = ::read(file, part, sizeof part);
        if (size > 0) data.append(part, size);
        else if (size == 0) close();
        else if (errno != EINTR) break;
    }
    return data.size() > before;
}

void MediaProcess::Channel::close() {
    if (notifier) {
        // This may run inside the notifier's own signal.
        notifier->setEnabled(false);
        notifier.release()->deleteLater();
    }
    if (file >= 0) ::close(file);
    file = -1;
}

MediaProcess::MediaProcess(QObject *parent) : QObject(parent) {}

MediaProcess::~MediaProcess() {
    if (current == QProcess::NotRunning) return;
    blockSignals(true);
    kill();
    if (pid < 0 || waitForFinished()) return;
    // Even SIGKILL has to wait for some network drives. Don't leave a zombie once it gets through.
    std::thread([pid = pid] { while (waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {} }).detach();
    for (auto *channel : {&output, &errors, &ending}) channel->close();
}

void MediaProcess::setStandardErrorFile(const QString &file) {
    Q_ASSERT(file == nullDevice());
    dropErrors = file == nullDevice();
}

void MediaProcess::watch(Channel &channel, void (MediaProcess::*ready)()) {
    // Without an event loop, only the wait functions make progress.
    if (!QAbstractEventDispatcher::instance()) return;
    channel.notifier = std::make_unique<QSocketNotifier>(channel.file, QSocketNotifier::Read);
    connect(channel.notifier.get(), &QSocketNotifier::activated, this, ready);
}

void MediaProcess::start(const QString &program, const QStringList &arguments) {
    if (current != QProcess::NotRunning) {
        qWarning("MediaProcess::start: Process is already running");
        return;
    }
    ++run;
    name = program;
    output.data.clear();
    errors.data.clear();
    code = 0;
    status = QProcess::NormalExit;
    current = QProcess::Starting;

    const auto path = program.contains('/') ? program : QStandardPaths::findExecutable(program);
    int out[2]{-1, -1}, err[2]{-1, -1};
    const auto open = [](int (&ends)[2]) {
        if (pipe(ends)) return false;
        for (int end : ends) fcntl(end, F_SETFD, FD_CLOEXEC);
        fcntl(ends[0], F_SETFL, O_NONBLOCK);
        return true;
    };
    const int events = kqueue();
    if (events >= 0) fcntl(events, F_SETFD, FD_CLOEXEC);
    if (!path.isEmpty() && events >= 0 && open(out) && (dropErrors || open(err)))
        pid = SpawnedProcess::start(path, arguments, out[1], err[1]);
    for (int end : {out[1], err[1]})
        if (end >= 0) ::close(end);
    output.file = out[0];
    errors.file = err[0];
    ending.file = events;
    if (pid < 0) {
        for (auto *channel : {&output, &errors, &ending}) channel->close();
        // QProcess never reports this from inside start() either.
        QMetaObject::invokeMethod(this, [this, now = run] {
            if (run == now && current == QProcess::Starting) failToStart();
        }, Qt::QueuedConnection);
        return;
    }
    current = QProcess::Running;
    watch(output, &MediaProcess::readOutput);
    if (errors.file >= 0) watch(errors, &MediaProcess::readErrors);
    struct kevent change;
    EV_SET(&change, pid, EVFILT_PROC, EV_ADD, NOTE_EXIT, 0, nullptr);
    if (kevent(events, &change, 1, nullptr, 0, nullptr) < 0) {
        // It has ended already. An event that is always ready takes its place.
        struct kevent ready[2];
        EV_SET(&ready[0], 1, EVFILT_USER, EV_ADD, 0, 0, nullptr);
        EV_SET(&ready[1], 1, EVFILT_USER, 0, NOTE_TRIGGER, 0, nullptr);
        kevent(events, ready, 2, nullptr, 0, nullptr);
    }
    watch(ending, &MediaProcess::end);
}

void MediaProcess::kill() {
    if (pid > 0) ::kill(pid, SIGKILL);
}

void MediaProcess::failToStart() {
    current = QProcess::NotRunning;
    emit errorOccurred(QProcess::FailedToStart);
}

void MediaProcess::readOutput() {
    if (output.read()) emit readyReadStandardOutput();
}

void MediaProcess::readErrors() { errors.read(); }

void MediaProcess::end() {
    const QPointer<MediaProcess> self(this);
    const auto now = run;
    // Everything the program wrote is in the pipes by now.
    constexpr auto all = std::numeric_limits<qsizetype>::max();
    errors.read(all);
    if (output.read(all)) emit readyReadStandardOutput();
    // The receiver may have deleted this, or waited for the end itself.
    if (!self || run != now || pid < 0) return;
    int result = 0;
    pid_t reaped;
    do reaped = waitpid(pid, &result, 0); while (reaped < 0 && errno == EINTR);
    pid = -1;
    for (auto *channel : {&output, &errors, &ending}) channel->close();
    const bool crashed = reaped < 0 || !WIFEXITED(result);
    status = crashed ? QProcess::CrashExit : QProcess::NormalExit;
    code = crashed ? (reaped < 0 ? -1 : WTERMSIG(result)) : WEXITSTATUS(result);
    current = QProcess::NotRunning;
    if (crashed) emit errorOccurred(QProcess::Crashed);
    if (self && run == now) emit finished(code, status);
}

bool MediaProcess::waitForStarted(int) {
    if (current == QProcess::Starting) failToStart();
    return current == QProcess::Running;
}

bool MediaProcess::waitForFinished(int msecs) {
    if (current == QProcess::Starting) failToStart();
    if (current == QProcess::NotRunning) return false;
    const QPointer<MediaProcess> self(this);
    const auto now = run;
    QDeadlineTimer deadline(msecs);
    for (;;) {
        pollfd files[]{{ending.file, POLLIN, 0}, {output.file, POLLIN, 0}, {errors.file, POLLIN, 0}};
        const auto left = deadline.remainingTime();
        if (poll(files, 3, int(std::min<qint64>(left, 60000))) > 0) {
            if (files[0].revents) {
                end();
                return true;
            }
            if (files[2].revents) readErrors();
            if (files[1].revents) readOutput();
            // The receiver may have deleted this, or waited for the end itself.
            if (!self || run != now || pid < 0) return true;
        }
        if (deadline.hasExpired()) return false;
    }
}
