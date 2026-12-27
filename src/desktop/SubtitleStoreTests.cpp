#include "SubtitleStore.h"
#include "Profile.h"
#include <QCoreApplication>
#include <QUuid>

#define CHECK(expr) do { if (!(expr)) { qCritical("Failed at line %d: %s", __LINE__, #expr); return false; } } while (false)

using namespace SubtitleStore;

namespace {
// Uses the real credential store, under names no edition of Player has.
bool check(const QString &credential, const QString &neighbor) {
    QByteArray data;
    CHECK(read(credential, Service::SubDL, data) == Found::No);
    CHECK(write(credential, Service::OpenSubtitles, R"({"key":"old","token":"old"})") && write(neighbor, Service::OpenSubtitles, "neighbor"));
    CHECK(save("first-key") && load(data) && data == "first-key");
    CHECK(save("second-key") && load(data) && data == "second-key");
    // Forgetting OpenSubtitles leaves the SubDL key and every other credential alone.
    CHECK(forgetOpenSubtitles() && read(credential, Service::OpenSubtitles, data) == Found::No);
    CHECK(load(data) && data == "second-key");
    CHECK(read(neighbor, Service::OpenSubtitles, data) == Found::Yes && data == "neighbor");
    CHECK(forgetOpenSubtitles());
    CHECK(save({}) && !load(data) && save({}));
    return true;
}
}

// Not part of CTest, because a machine without a desktop session has no credential store.
//   subtitle-store-tests                 every step, with names made up for this run
//   subtitle-store-tests old <name>      saves an old key, to lock the store afterwards
//   subtitle-store-tests locked <name>   the old key has to wait, without a password prompt
//   subtitle-store-tests forget <name>   once unlocked, the old key goes
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const auto mode = app.arguments().value(1), given = app.arguments().value(2);
    const auto name = "com.406labs.player.store-test." + (given.isEmpty() ? QUuid::createUuid().toString(QUuid::WithoutBraces) : given);
    auto identity = Profile::release();
    identity.credential = name;
    Profile::apply(identity);
    if (!Profile::credentialFallbacks().isEmpty()) return 1;
    if (!mode.isEmpty()) {
        QByteArray data;
        const bool passed = mode == "old" ? write(name, Service::OpenSubtitles, "old")
            : mode == "locked" ? !forgetOpenSubtitles()
            : mode == "forget" && forgetOpenSubtitles() && read(name, Service::OpenSubtitles, data) == Found::No;
        qInfo("%s %s", passed ? "PASS" : "FAIL", qPrintable(mode));
        return passed ? 0 : 1;
    }
    const auto neighbor = name + ".neighbor";
    const bool passed = check(name, neighbor);
    for (const auto &credential : {name, neighbor})
        for (auto service : {Service::SubDL, Service::OpenSubtitles}) write(credential, service, {});
    if (passed) qInfo("PASS credentials are saved, replaced and forgotten");
    return passed ? 0 : 1;
}
