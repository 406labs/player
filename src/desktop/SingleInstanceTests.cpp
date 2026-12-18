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
bool launch(const QString &name, const QString &media, const QString &activation = {}) {
    auto result = std::async(std::launch::async, [name, media, activation] {
        return SingleInstance(name).forward(media, activation);
    });
    waitFor([&] { return result.wait_for(std::chrono::seconds(0)) == std::future_status::ready; });
    return result.get();
}
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    CHECK(SingleInstance::userName(false).startsWith("406labs-player-"));
    CHECK(SingleInstance::userName(true) != SingleInstance::userName(false));
    // Never collide with a Player the developer has open.
    const auto name = "player-instance-test-" + QUuid::createUuid().toString(QUuid::Id128).left(12);
    QStringList received;
    QStringList tokens;

    auto first = std::make_unique<SingleInstance>(name);
    CHECK(!first->forward("First.mkv", {}, 200));
    CHECK(first->listen([&](const QString &media, const QString &activation) {
        received << media;
        tokens << activation;
    }));

    // A later launch hands its file over, made absolute because its working folder differs.
    CHECK(launch(name, "Second episode.mkv"));
    CHECK(waitFor([&] { return received.size() == 1; }));
    CHECK(received[0] == QFileInfo("Second episode.mkv").absoluteFilePath());

    // Opening several files at once starts one launch per file. A plain launch only raises the window.
    const QString accented = QDir::temp().filePath(QStringLiteral("Café — S01E02.mp4"));
    for (const auto &media : {QString("a.mkv"), accented, QString()}) CHECK(launch(name, media));
    CHECK(waitFor([&] { return received.size() == 4; }));
    CHECK(received[1] == QFileInfo("a.mkv").absoluteFilePath() && received[2] == accented && received[3].isEmpty());
    CHECK(tokens.join("").isEmpty());

    // A Wayland launch passes its activation token so the running window can take focus.
    CHECK(launch(name, "Token.mkv", "token-1"));
    CHECK(launch(name, {}, "token-2"));
    CHECK(waitFor([&] { return received.size() == 6; }));
    CHECK(received[4] == QFileInfo("Token.mkv").absoluteFilePath() && tokens[4] == "token-1");
    CHECK(received[5].isEmpty() && tokens[5] == "token-2");

    // A launch that arrives while Player is still starting waits for it.
    auto early = std::async(std::launch::async, [name] { return SingleInstance(name).forward("Early.mkv"); });
    QThread::sleep(1);
    CHECK(waitFor([&] { return early.wait_for(std::chrono::seconds(0)) == std::future_status::ready; }) && early.get());
    CHECK(waitFor([&] { return received.size() == 7; }) && received[6].endsWith("Early.mkv") && tokens[6].isEmpty());

    // Quitting releases the session, including the lock, for the next launch.
    first.reset();
    SingleInstance next(name);
    CHECK(!next.forward("Next.mkv", {}, 200));
    CHECK(next.listen([](const QString &, const QString &) {}));
}
