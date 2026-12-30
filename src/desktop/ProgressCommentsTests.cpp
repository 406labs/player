// Runs itself again as a small Player that quits while the file manager is still busy with a comment.
#include "ProgressComments.h"
#include "Quitting.h"
#include "TestWait.h"
#include <QCoreApplication>
#include <QFile>
#include <QSemaphore>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>

#define CHECK(test) do { if (!(test)) { qCritical("Failure at %d: %s", __LINE__, #test); return 1; } } while (false)

namespace {
// Stands in for the script that asks Finder. It notes what it writes, and holds on until it's let go.
struct Script {
    ProgressComments::Result result{true};
    QSemaphore begun, go;
    QStringList written;
    ProgressComments::Write write() {
        return [this](const QString &path, int percent) {
            begun.release();
            go.acquire();
            written << path.section('/', -1) + ' ' + QString::number(percent);
            return result;
        };
    }
};

bool create(const QString &path) { return QFile(path).open(QFile::WriteOnly); }

int quitEarly(QCoreApplication &app, const QString &folder) {
    Script stuck;
    ProgressComments comments(stuck.write(), true);
    comments.add(folder + "/One", 30);
    CHECK(stuck.begun.tryAcquire(1, patience * 1000));
    // As the last save does while Player quits.
    QObject::connect(&app, &QCoreApplication::aboutToQuit, [&] {
        comments.add(folder + "/One", 31);
        comments.add(folder + "/Two", 50);
        comments.add(folder + "/Away", 70);
    });
    QTimer::singleShot(0, &app, &QCoreApplication::quit);
    const int code = app.exec();
    Quitting::limit(code);
    return code;
}

int run(const QString &folder) {
    const auto one = folder + "/One", two = folder + "/Two", away = folder + "/Away";
    const auto noted = [] { return QSettings().contains("finder/unwritten"); };
    CHECK(create(one) && create(two));
    {
        Script script;
        ProgressComments comments(script.write(), true);
        QList<bool> reported;
        QObject::connect(&comments, &ProgressComments::written, [&](ProgressComments::Result result) { reported << result.ok; });
        // What comes in meanwhile replaces what waits, and nothing is written twice.
        comments.add(one, 0);
        CHECK(!noted());
        comments.add(one, 10);
        CHECK(script.begun.tryAcquire(1, patience * 1000) && noted());
        for (int percent : {11, 12, 13}) comments.add(one, percent);
        script.go.release(100);
        CHECK(waitUntil([&] { return reported.size() == 2; }, {}) && !noted());
        comments.add(one, 13);
        CHECK(!noted());
        comments.add(two, 13);
        CHECK(waitUntil([&] { return reported.size() == 3; }, {}));
        CHECK(script.written == QStringList({"One 10", "One 13", "Two 13"}));
        // One that failed is written with the next save.
        script.result.ok = false;
        comments.add(one, 20);
        CHECK(waitUntil([&] { return reported.size() == 4; }, {}) && !reported.last() && !noted());
        script.result.ok = true;
        comments.add(one, 20);
        CHECK(waitUntil([&] { return reported.size() == 5; }, {}) && reported.last());
        // Without permission it stops, until comments are turned on again.
        script.result = {false, true};
        comments.add(one, 21);
        CHECK(waitUntil([&] { return reported.size() == 6; }, {}));
        comments.add(one, 22);
        CHECK(!noted());
        script.result = {true};
        comments.setEnabled(false);
        comments.add(one, 23);
        CHECK(!noted());
        comments.setEnabled(true);
        comments.add(one, 23);
        CHECK(waitUntil([&] { return reported.size() == 7; }, {}));
        CHECK(script.written.last() == "One 23" && script.written.size() == 7);
    }
    // Quitting doesn't wait for the file manager, and nothing is lost.
    CHECK(QProcess::execute(QCoreApplication::applicationFilePath(), {folder}) == 0);
    CHECK(noted());
    for (const QStringList &expected : {QStringList{"One 31", "Two 50"}, QStringList{"Away 70"}, QStringList{}}) {
        Script script;
        script.go.release(100);
        { const ProgressComments comments(script.write(), true); }
        CHECK(script.written == expected);
        // A file on a drive that's away waits for it.
        CHECK(noted() == !QFile::exists(away));
        CHECK(create(away));
    }
    // With comments off, there's nothing to write later either.
    CHECK(QProcess::execute(QCoreApplication::applicationFilePath(), {folder}) == 0 && noted());
    Script script;
    { const ProgressComments comments(script.write(), false); }
    CHECK(script.written.isEmpty() && !noted());
    return 0;
}
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName("player-test");
    QCoreApplication::setApplicationName("progress-comments");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    const auto folder = app.arguments().value(1);
    const QTemporaryDir temporary;
    CHECK(temporary.isValid());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, folder.isEmpty() ? temporary.path() : folder);
    return folder.isEmpty() ? run(temporary.path()) : quitEarly(app, folder);
}
