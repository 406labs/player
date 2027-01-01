#include "SmokeHelpers.h"
#include <QCoreApplication>
#include <QDir>
#include <QTemporaryDir>
#include <atomic>
#include <thread>

#define CHECK(test) do { if (!(test)) { qCritical("Failure at %d: %s", __LINE__, #test); return 1; } } while (0)

namespace {
QStringList messages;

void record(QtMsgType, const QMessageLogContext &, const QString &text) {
    messages << text;
}

// What a run prints, and its exit code.
template<typename Run>
QStringList printed(int expected, Run run) {
    messages.clear();
    const auto before = qInstallMessageHandler(record);
    const int code = neverSilent(run);
    qInstallMessageHandler(before);
    return code == expected ? messages : QStringList{"another exit code"};
}

QByteArray contents(const QString &path) {
    QFile file(path);
    return file.open(QFile::ReadOnly) ? file.readAll() : QByteArray();
}

// Something keeps the file from being changed, until a while after the change was tried for the first time.
template<typename Change>
bool outlasts(const QString &path, Change change) {
    std::atomic_bool busy = false, tried = false;
    std::thread other([&] {
#ifdef Q_OS_WIN
        QFile reader(path);
        if (!reader.open(QFile::ReadOnly)) return;
#else
        // Elsewhere an open file can be changed, but one that is a folder can't.
        if ((QFile::exists(path) && !QFile::remove(path)) || !QDir().mkpath(path)) return;
#endif
        busy = true;
        while (!tried) QThread::msleep(1);
        QThread::msleep(200);
#ifndef Q_OS_WIN
        QDir().rmdir(path);
#endif
    });
    QElapsedTimer clock;
    clock.start();
    while (!busy && clock.elapsed() < 30000) QThread::msleep(1);
    // Without trying again, neither works.
    QSaveFile once(path);
    const bool stuck = busy && !(once.open(QFile::WriteOnly) && once.write("once") == 4 && once.commit()) && !QFile::remove(path);
    tried = true;
    const bool changed = change();
    other.join();
    return stuck && changed;
}
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir folder;
    CHECK(folder.isValid());

    // A check that stops in silence gets a line that says where. One with a reason doesn't get a second one.
    CHECK(printed(1, [] { qInfo("PASS one"); qInfo("PASS two"); return 1; }) ==
          QStringList({"PASS one", "PASS two", "FAIL a check stopped without a reason, right after: PASS two"}));
    CHECK(printed(2, [] { return 2; }) == QStringList({"FAIL a check stopped without a reason, before any had passed"}));
    CHECK(printed(1, [] { qInfo("PASS one"); qCritical() << "FAIL" << "two"; return 1; }) == QStringList({"PASS one", "FAIL two"}));
    CHECK(printed(1, [] { qCritical("FAIL one"); qInfo("PASS two"); return 1; }).size() == 3);
    CHECK(printed(0, [] { qInfo("PASS one"); return 0; }) == QStringList({"PASS one"}));

    const auto shared = folder.filePath("shared");
    CHECK(replaceShared(shared, "50") && contents(shared) == "50" && replaceShared(shared, "64") && contents(shared) == "64");
    CHECK(outlasts(shared, [&] { return replaceShared(shared, "80"); }) && contents(shared) == "80");
    CHECK(outlasts(shared, [&] { return removeShared(shared); }) && !QFile::exists(shared));
    CHECK(removeShared(shared)); // It's gone already.

    // When it stays busy, they say why.
    CHECK(QDir().mkpath(shared));
    for (const bool removes : {false, true}) {
        const auto lines = printed(1, [&] { return (removes ? removeShared(shared, 50) : replaceShared(shared, "50", 50)) ? 0 : 1; });
        CHECK(lines.size() == 1 && lines[0].startsWith(removes ? "FAIL can't remove shared after " : "FAIL can't replace shared after ") &&
              !lines[0].endsWith(": ") && !lines[0].endsWith("Unknown error"));
    }
    return 0;
}
