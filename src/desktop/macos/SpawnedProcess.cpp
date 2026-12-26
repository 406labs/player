#include "SpawnedProcess.h"
#include <QElapsedTimer>
#include <QFile>
#include <cerrno>
#include <crt_externs.h>
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

// Starts the program with standard error going to errors. Returns -1 if it can't start.
static pid_t start(const QString &program, const QStringList &arguments, int errors) {
    // The same encoding QProcess uses for a path and its arguments.
    std::vector<QByteArray> encoded{QFile::encodeName(program)};
    for (const auto &argument : arguments) encoded.push_back(QFile::encodeName(argument));
    std::vector<char *> argv;
    for (auto &argument : encoded) argv.push_back(argument.data());
    argv.push_back(nullptr);

    posix_spawn_file_actions_t files;
    posix_spawn_file_actions_init(&files);
    posix_spawn_file_actions_adddup2(&files, errors, STDERR_FILENO);
    posix_spawn_file_actions_addopen(&files, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_addopen(&files, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);
    posix_spawnattr_t options;
    posix_spawnattr_init(&options);
    // Player ignores SIGPIPE once it has used a QProcess, and a program would inherit that.
    sigset_t defaults;
    sigemptyset(&defaults);
    sigaddset(&defaults, SIGPIPE);
    posix_spawnattr_setsigdefault(&options, &defaults);
    // Only the three files above reach the program.
    posix_spawnattr_setflags(&options, POSIX_SPAWN_SETSIGDEF | POSIX_SPAWN_CLOEXEC_DEFAULT);
    pid_t pid = -1;
    const int failure = posix_spawn(&pid, argv[0], &files, &options, argv.data(), *_NSGetEnviron());
    posix_spawnattr_destroy(&options);
    posix_spawn_file_actions_destroy(&files);
    return failure ? -1 : pid;
}

SpawnedProcess::Result SpawnedProcess::run(const QString &program, const QStringList &arguments,
                                           const std::function<qint64()> &limitMs) {
    Result result;
    int errors[2];
    if (pipe(errors)) return result;
    for (int end : errors) fcntl(end, F_SETFD, FD_CLOEXEC);
    fcntl(errors[0], F_SETFL, O_NONBLOCK);
    const pid_t pid = start(program, arguments, errors[1]);
    close(errors[1]);
    if (pid < 0) {
        close(errors[0]);
        return result;
    }

    QElapsedTimer elapsed, sinceKill;
    elapsed.start();
    for (;;) {
        int status = 0;
        const pid_t reaped = waitpid(pid, &status, WNOHANG);
        const bool ended = reaped == pid || (reaped < 0 && errno != EINTR);
        char part[4096];
        ssize_t size;
        // Everything a program wrote is in the pipe by the time it has ended.
        do {
            size = read(errors[0], part, sizeof part);
            if (size > 0) result.error.append(part, size);
        } while (ended && size > 0);
        if (ended) {
            result.ok = reaped == pid && !sinceKill.isValid() && WIFEXITED(status) && WEXITSTATUS(status) == 0;
            break;
        }
        if (!sinceKill.isValid() && elapsed.elapsed() >= limitMs()) {
            kill(pid, SIGKILL);
            sinceKill.start();
        }
        // Quitting must not hang on a program that even SIGKILL can't end.
        if (sinceKill.isValid() && sinceKill.elapsed() >= 500) break;
        // The pipe closes as the program ends, which ends this wait early. A program that closes
        // it sooner is checked on often instead.
        pollfd waiting{errors[0], POLLIN, 0};
        poll(&waiting, size == 0 ? 0 : 1, size == 0 ? 10 : 250);
    }
    close(errors[0]);
    return result;
}
