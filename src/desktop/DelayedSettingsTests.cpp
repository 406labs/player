#include "DelayedSettings.h"
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <QThread>
#include <memory>

#define CHECK(test) do { if (!(test)) { qCritical() << __LINE__ << #test; return 1; } } while (false)

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName("player-test");
    QCoreApplication::setApplicationName("delayed-settings");
    QTemporaryDir folder;
    CHECK(folder.isValid());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, folder.path());
    const auto path = QSettings().fileName();
    // A new QSettings would save the waiting changes, so read the file itself.
    const auto saved = [&path](const QByteArray &line) {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) && file.readAll().replace("\r\n", "\n").contains('\n' + line + '\n');
    };
    const auto wait = [](const auto &done) {
        QElapsedTimer clock;
        clock.start();
        while (!done() && clock.elapsed() < 10000) {
            QCoreApplication::processEvents();
            QThread::msleep(5);
        }
        return done();
    };

    auto settings = std::make_unique<DelayedSettings>();
    for (int step = 1; step <= 50; ++step) {
        settings->setValue("volume", step);
        QCoreApplication::sendPostedEvents(settings.get());
        CHECK(!QFile::exists(path));
    }
    CHECK(wait([&] { return QFile::exists(path); }));
    CHECK(saved("volume=50"));

    // The rest of Player reads and removes a value that still waits.
    settings->setValue("volume", 60);
    CHECK(QSettings().value("volume") == 60);
    settings->setValue("volume", 61);
    QSettings().remove("volume");
    settings->setValue("other", 1);
    CHECK(wait([&] { return saved("other=1"); }));
    CHECK(!saved("volume=61") && !QSettings().contains("volume"));

    // Removing a value waits too, and still reaches the file.
    settings->remove("other");
    QCoreApplication::sendPostedEvents(settings.get());
    CHECK(saved("other=1"));
    CHECK(wait([&] { return !saved("other=1"); }));

    // Quitting right after a change saves it before anything is destroyed.
    QTimer::singleShot(0, &app, [&] {
        settings->setValue("volume", 70);
        QCoreApplication::quit();
    });
    app.exec();
    CHECK(saved("volume=70"));

    settings->setValue("volume", 80);
    CHECK(saved("volume=70"));
    settings.reset();
    CHECK(saved("volume=80"));
    return 0;
}
