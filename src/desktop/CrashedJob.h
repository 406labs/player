#pragma once
// Lets a test run itself again as a Player that crashes during a job, and then clean up as the next start does.
#include "JobFolder.h"
#include "TestWait.h"
#include <QDir>
#include <QProcess>
#include <cstdlib>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace {
// Whether this is the copy that crashes. Call it before the job starts.
bool willCrash() {
    JobFolder::notes = qEnvironmentVariable("PLAYER_TEST_CRASH");
    return !JobFolder::notes.isEmpty();
}

// Ends the program once its job has a folder, without any cleaning up. False if it never gets one.
bool crashDuringJob() {
    if (!waitUntil([] { return !QDir(JobFolder::notes).isEmpty(); }, {})) return false;
#ifdef Q_OS_WIN
    // _Exit stops the other threads here, but then still lets each library clean up. That never ends
    // if a stopped thread had a lock the clean-up needs, such as one that was starting a download.
    TerminateProcess(GetCurrentProcess(), 0);
#endif
    std::_Exit(0);
}

// Whether the copy's folder stayed on disk and the next start removes it. Scratch is an empty folder for its files.
bool removedAfterCrash(const QString &scratch, const QString &name) {
    const auto temporary = scratch + "/temporary", notes = scratch + "/notes";
    if (!QDir().mkpath(temporary)) return false;
    // The copy runs the whole test again, so it sets these itself.
    auto environment = QProcessEnvironment::systemEnvironment();
    for (const auto &variable : environment.keys())
        if (variable.startsWith("PLAYER_TEST_")) environment.remove(variable);
    for (const char *variable : {"TMPDIR", "TMP", "TEMP", "SystemTemp"}) environment.insert(variable, temporary);
    environment.insert("PLAYER_TEST_CRASH", notes);
    QProcess copy;
    copy.setProcessEnvironment(environment);
    copy.setProcessChannelMode(QProcess::ForwardedChannels);
    copy.start(QCoreApplication::applicationFilePath(), QCoreApplication::arguments().mid(1));
    if (!copy.waitForFinished(patience * 1000)) {
        qCritical() << "The copy hasn't ended:" << copy.errorString();
        for (const auto &line : whereStuck(copy.processId())) qCritical().noquote() << "  " << line;
        return false;
    }
    if (copy.exitStatus() != QProcess::NormalExit || copy.exitCode()) return false;
    const auto left = QDir(notes).entryList(QDir::Files);
    QFile note(notes + "/" + left.value(0));
    if (left.size() != 1 || !note.open(QFile::ReadOnly)) return false;
    const auto folder = QString::fromUtf8(note.readAll());
    note.close();
    if (!QFileInfo(folder).isDir() || !QFileInfo(folder).fileName().contains(name)) return false;
    // A program the copy had started may need a moment to end, and Windows keeps the files it uses.
    JobFolder::notes = notes;
    const bool removed = waitUntil([&] {
        JobFolder::removeAbandoned();
        return !QFileInfo::exists(folder) && QDir(notes).isEmpty();
    }, {});
    JobFolder::notes.clear();
    return removed;
}
}
