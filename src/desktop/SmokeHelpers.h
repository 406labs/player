#pragma once
// Keeps the smoke checks from stopping in silence, or because of a file that is busy for a moment.
#include <QDebug>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QThread>
#include <mutex>

// Runs checks. If they fail and the last result isn't a FAIL line, this adds one, so that no check can stop a run in silence.
template<typename Run>
int neverSilent(Run run) {
    static std::mutex lock;
    static QString last;
    static QtMessageHandler print;
    last.clear();
    print = qInstallMessageHandler(nullptr);
    qInstallMessageHandler([](QtMsgType type, const QMessageLogContext &context, const QString &text) {
        if (text.startsWith("PASS") || text.startsWith("FAIL")) {
            const std::lock_guard guard(lock);
            last = text;
        }
        print(type, context, text);
    });
    const int code = run();
    qInstallMessageHandler(print);
    const std::lock_guard guard(lock);
    if (code && !last.startsWith("FAIL"))
        qCritical().noquote() << "FAIL a check stopped without a reason," << (last.isEmpty() ? "before any had passed" : "right after: " + last);
    return code;
}

// For files that a check shares with a simulated program. Windows can't replace or remove a file while another program
// has it open, not even for the moment it takes to read it. So these try again for a while, and say why if they give up.
template<typename Change>
bool changeShared(const char *what, const QString &path, int patienceMs, Change change) {
    QElapsedTimer clock;
    clock.start();
    while (true) {
        const QString problem = change();
        if (problem.isEmpty()) return true;
        if (clock.elapsed() >= patienceMs) {
            qCritical().noquote() << "FAIL can't" << what << QFileInfo(path).fileName() << "after" << clock.elapsed() << "ms:" << problem;
            return false;
        }
        QThread::msleep(5);
    }
}

inline bool replaceShared(const QString &path, const QByteArray &data, int patienceMs = 10000) {
    return changeShared("replace", path, patienceMs, [&] {
        QSaveFile file(path);
        return file.open(QFile::WriteOnly) && file.write(data) == data.size() && file.commit() ? QString() : file.errorString();
    });
}

inline bool removeShared(const QString &path, int patienceMs = 10000) {
    return changeShared("remove", path, patienceMs, [&] {
        QFile file(path);
        return file.remove() || !file.exists() ? QString() : file.errorString();
    });
}
