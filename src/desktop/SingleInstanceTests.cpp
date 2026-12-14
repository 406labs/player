#include "SingleInstance.h"
#include <QCoreApplication>
#include <QDebug>
#include <QDeadlineTimer>
#include <QDir>
#include <QFileInfo>
#include <QThread>
#include <QUuid>
#include <future>
#include <memory>
#define CHECK(test) do { if (!(test)) { qCritical() << __LINE__ << #test; return 1; } } while (false)

namespace {
bool waitFor(const std::function<bool()> &done) {
    const QDeadlineTimer deadline(10000);
    while (!done() && !deadline.hasExpired()) QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    return done();
}

// A later launch is a separate process, so the running Player keeps its event loop.
// Run the launch on another thread while this one keeps serving.
bool launch(const QString &name, const QString &media) {
    auto result = std::async(std::launch::async, [name, media] { return SingleInstance(name).forward(media); });
    waitFor([&] { return result.wait_for(std::chrono::seconds(0)) == std::future_status::ready; });
    return result.get();
}
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    // Never collide with a Player the developer has open.
    const auto name = "player-instance-test-" + QUuid::createUuid().toString(QUuid::Id128).left(12);
    QStringList received;

    auto first = std::make_unique<SingleInstance>(name);
    CHECK(!first->forward("First.mkv", 200));
    CHECK(first->listen([&](const QString &media) { received << media; }));

    // A later launch hands its file over, made absolute because its working folder differs.
    CHECK(launch(name, "Second episode.mkv"));
    CHECK(waitFor([&] { return received.size() == 1; }));
    CHECK(received[0] == QFileInfo("Second episode.mkv").absoluteFilePath());

    // Opening several files at once starts one launch per file. A plain launch only raises the window.
    const QString accented = QDir::temp().filePath(QStringLiteral("Café — S01E02.mp4"));
    for (const auto &media : {QString("a.mkv"), accented, QString()}) CHECK(launch(name, media));
    CHECK(waitFor([&] { return received.size() == 4; }));
    CHECK(received[1] == QFileInfo("a.mkv").absoluteFilePath() && received[2] == accented && received[3].isEmpty());

    // A launch that arrives while Player is still starting waits for it.
    auto early = std::async(std::launch::async, [name] { return SingleInstance(name).forward("Early.mkv"); });
    QThread::sleep(1);
    CHECK(waitFor([&] { return early.wait_for(std::chrono::seconds(0)) == std::future_status::ready; }) && early.get());
    CHECK(waitFor([&] { return received.size() == 5; }) && received[4].endsWith("Early.mkv"));

    // Quitting releases the session, including the lock, for the next launch.
    first.reset();
    SingleInstance next(name);
    CHECK(!next.forward("Next.mkv", 200));
    CHECK(next.listen([](const QString &) {}));
}
