#pragma once
// Waits for a result in a test. The limit is only there for a hang, as GitHub's Windows computers can be many times
// slower than a Mac. When it gives up, it says how far each job was and which program it was waiting for.
#include "MediaProcess.h"
#include "StuckProgram.h"
#include <QCoreApplication>
#include <QDebug>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QThread>
#include <QVariant>

namespace {
constexpr int patience = 60;
// In seconds too, for a stand-in that has to be stopped. One that ends by itself while the test
// still waits would look like one that was.
constexpr int beyondPatience = patience + 30;
// When it says so for the first time. Player itself ends an FFmpeg that takes 45 seconds and goes on,
// so the test would fail later without a trace of the program that was stuck.
constexpr int suspicious = 30;

void describe(const QList<const QObject *> &jobs) {
    for (const auto *job : jobs) {
        const auto programs = job->findChildren<MediaProcess *>();
        const auto status = job->property("status").toString(), error = job->property("error").toString();
        if (programs.isEmpty() && status.isEmpty() && error.isEmpty()) continue;
        qCritical().noquote() << "  " << job->metaObject()->className() << status << error;
        for (const auto *program : programs) {
            qCritical().noquote() << "     " << QFileInfo(program->program()).fileName() << "process" << program->processId()
                << (program->state() == QProcess::Running ? "is running" : program->state() == QProcess::Starting ? "is starting" : "has ended");
            if (program->state() == QProcess::NotRunning) continue;
            for (const auto &line : whereStuck(program->processId())) qCritical().noquote() << "        " << line;
        }
    }
}

template<typename Condition>
bool waitUntil(Condition condition, const QList<const QObject *> &jobs) {
    QElapsedTimer clock;
    clock.start();
    bool told = false;
    while (!condition()) {
        if (!told && clock.elapsed() >= suspicious * 1000) {
            told = true;
            qCritical("Still waiting after %d seconds", suspicious);
            describe(jobs);
        }
        if (clock.elapsed() < patience * 1000) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
            // Leaves the processor to the programs it's waiting for.
            QThread::msleep(1);
            continue;
        }
        qCritical("Gave up after %d seconds", patience);
        describe(jobs);
        return false;
    }
    return true;
}
}
