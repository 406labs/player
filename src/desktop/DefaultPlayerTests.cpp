#include "DefaultPlayer.h"
#include "WindowsIntegration.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QTemporaryDir>
#include <QThread>
#include <atomic>

#define CHECK(test) do { if (!(test)) { qCritical() << __LINE__ << #test; return 1; } } while (false)

static bool settled(DefaultPlayer &player) {
    QElapsedTimer timer;
    timer.start();
    while (player.checking() && timer.elapsed() < 3000) {
        QCoreApplication::processEvents();
        QThread::msleep(1);
    }
    return !player.checking();
}

// One question for video and audio, on an empty History.
static int emptyHistory() {
    using Kind = DefaultPlayer::Kind;
    QSettings settings;
    struct Desk {
        QStringList others{"v1", "v2", "a1", "a2"}, asked, declines;
        int requests = 0;
        bool settingsOnly = false, unknown = false;
        std::atomic<bool> slow = false;
        DefaultPlayer::System system(Kind kind) {
            return {kind, kind == Kind::Video ? QStringList{"v1", "v2"} : QStringList{"a1", "a2"},
                [this](const QString &type) -> std::optional<bool> {
                    while (slow) QThread::msleep(1);
                    if (unknown && type.startsWith('a')) return std::nullopt;
                    return !others.contains(type);
                },
                [this](const QStringList &missing, DefaultPlayer::Completion done) {
                    ++requests;
                    if (settingsOnly) return done(true);
                    // Like the Mac: ask about each type and stop at the first refusal.
                    for (const auto &type : missing) {
                        asked << type;
                        if (declines.contains(type)) return done(false);
                        others.removeAll(type);
                    }
                    done(true);
                }, settingsOnly};
        }
    };
    struct Copy {
        DefaultPlayer video, audio;
        DefaultOffer offer{video, audio};
        explicit Copy(Desk &desk) : video(desk.system(Kind::Video)), audio(desk.system(Kind::Audio)) {}
        bool ready() { return settled(video) && settled(audio); }
        bool open() { offer.prepare(); return ready(); }
    };
    {
        // Audio is left alone until the empty screen asks. Showing it changes nothing.
        Desk desk;
        Copy copy(desk);
        CHECK(copy.ready() && !copy.offer.offered() && !copy.audio.known());
        CHECK(copy.open() && copy.offer.offered() && copy.offer.video() && copy.offer.audio() && copy.offer.canChange());
        copy.offer.hidden();
        CHECK(copy.offer.offered() && settings.allKeys().isEmpty() && !desk.requests);
        // Leaving after a real look ends it here and above the cards.
        copy.offer.shown();
        copy.offer.hidden();
        CHECK(!copy.offer.offered() && !copy.video.offered());
        Copy next(desk);
        CHECK(next.open() && !next.offer.offered() && !next.video.offered() && !next.audio.known());
    }
    for (bool permanently : {false, true}) for (bool above : {false, true}) {
        // Either answer counts for both places, wherever it was given.
        settings.clear();
        Desk desk;
        Copy copy(desk);
        CHECK(copy.open() && copy.offer.offered() && copy.video.offered());
        if (above) copy.video.dismiss(permanently);
        else copy.offer.dismiss(permanently);
        CHECK(!copy.offer.offered() && !copy.video.offered() && !desk.requests);
        settings.setValue("defaultPlayer/nextOffer", QDateTime::currentSecsSinceEpoch() - 1);
        Copy later(desk);
        CHECK(later.open() && later.offer.offered() == !permanently && later.video.offered() == !permanently);
    }
    {
        // Seen above the cards, then the last card goes: don't ask again right away.
        settings.clear();
        Desk desk;
        Copy copy(desk);
        CHECK(copy.ready());
        copy.video.shown();
        copy.video.hidden();
        CHECK(copy.open() && !copy.offer.offered());
    }
    {
        settings.clear();
        Desk desk;
        Copy copy(desk);
        CHECK(copy.open());
        copy.offer.makeDefault();
        CHECK(copy.ready() && desk.asked == QStringList({"v1", "v2", "a1", "a2"}) && desk.requests == 2);
        CHECK(!copy.offer.offered() && copy.video.status() == "Yes" && copy.audio.status() == "Yes");
        copy.offer.makeDefault();
        CHECK(desk.requests == 2);
    }
    for (const auto &refused : {QString("v2"), QString("a2")}) {
        // Declining one keeps the accepted types and ends the questions, now and on the next launch.
        settings.clear();
        Desk desk;
        desk.declines << refused;
        Copy copy(desk);
        CHECK(copy.open());
        copy.offer.makeDefault();
        CHECK(copy.ready() && desk.asked.last() == refused && desk.asked.size() == (refused == "v2" ? 2 : 4));
        CHECK(!desk.others.contains("v1") && desk.others.contains(refused));
        CHECK(!copy.offer.offered() && !copy.video.offered());
        CHECK(copy.video.canChange() == (refused == "v2") && copy.audio.canChange());
        Copy next(desk);
        CHECK(next.open() && !next.offer.offered() && !next.video.offered());
    }
    for (bool video : {true, false}) {
        // Only name and change the kind that's missing.
        settings.clear();
        Desk desk;
        desk.others = video ? QStringList{"v2"} : QStringList{"a1"};
        Copy copy(desk);
        CHECK(copy.open() && copy.offer.offered() && copy.offer.video() == video && copy.offer.audio() == !video);
        copy.offer.makeDefault();
        CHECK(copy.ready() && desk.asked == (video ? QStringList{"v2"} : QStringList{"a1"}) && !copy.offer.offered());
        CHECK(settings.contains("defaultPlayer/nextOffer"));
    }
    {
        // Windows chooses every kind on the page that Settings opens, so open it once.
        settings.clear();
        Desk desk;
        desk.settingsOnly = true;
        Copy copy(desk);
        CHECK(copy.open());
        copy.offer.makeDefault();
        CHECK(copy.ready() && desk.requests == 1 && !copy.offer.offered());
    }
    {
        // Already the default, then a check in Settings finds another app: wait for the next launch.
        settings.clear();
        Desk desk;
        desk.others.clear();
        Copy copy(desk);
        CHECK(copy.open() && !copy.offer.offered());
        desk.others << "v1";
        copy.video.refresh();
        CHECK(copy.ready() && copy.video.canChange() && !copy.offer.offered());
    }
    {
        // A check in Settings keeps the question on screen, and drops a kind that's done.
        settings.clear();
        Desk desk;
        Copy copy(desk);
        CHECK(copy.open());
        // A quick check can finish before refresh() returns, so hold this one.
        desk.slow = true;
        copy.audio.refresh();
        const bool waits = copy.offer.offered() && !copy.offer.canChange();
        desk.slow = false;
        CHECK(waits);
        CHECK(copy.ready() && copy.offer.audio());
        copy.audio.makeDefault();
        CHECK(copy.ready() && copy.offer.offered() && copy.offer.video() && !copy.offer.audio());
    }
    {
        settings.clear();
        Desk desk;
        desk.unknown = true;
        Copy copy(desk);
        CHECK(copy.open() && copy.offer.offered() && copy.offer.video() && !copy.offer.audio());
    }
    {
        settings.clear();
        DefaultPlayer video({}), audio({});
        DefaultOffer none(video, audio);
        none.prepare();
        none.shown();
        none.makeDefault();
        CHECK(!none.offered() && !none.canChange() && settings.allKeys().isEmpty());
    }
    return 0;
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    app.setOrganizationName("PlayerDefaultTests");
    QTemporaryDir dir;
    CHECK(dir.isValid());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path());
    QSettings settings;
    DefaultPlayer unavailable({});
    unavailable.makeDefault();
    CHECK(!unavailable.offered() && !unavailable.canChange() && settings.allKeys().isEmpty());

    const QList<QStringList> platforms{
        {"public.mpeg-4", "org.matroska.mkv", "com.apple.quicktime-movie", "org.webmproject.webm", "public.avi"},
        WindowsIntegration::videoDefaults(),
        {"video/mp4", "video/x-matroska", "video/quicktime", "video/webm", "video/x-msvideo"}
    };
    for (const auto &types : platforms) {
        settings.clear();
        QStringList requested, others{types.at(1), types.last()};
        DefaultPlayer::System system{DefaultPlayer::Kind::Video, types,
            [&](const QString &type) { return !others.contains(type); },
            [&](const QStringList &missing, DefaultPlayer::Completion done) {
                requested = missing;
                others.clear();
                done(true);
            }};
        DefaultPlayer initial(system);
        CHECK(settled(initial) && initial.offered() && initial.canChange() && initial.status() == "No");
        initial.hidden();
        CHECK(initial.offered());
        CHECK(requested.isEmpty() && settings.allKeys().isEmpty());
        initial.shown();
        initial.hidden();
        CHECK(!initial.offered());
        DefaultPlayer ignored(system);
        CHECK(settled(ignored) && !ignored.offered() && ignored.canChange());
        initial.dismiss(false);
        CHECK(!initial.offered() && initial.canChange());
        const auto now = QDateTime::currentSecsSinceEpoch();
        CHECK(qAbs(settings.value("defaultPlayer/nextOffer").toLongLong() - now - 14 * 86400) < 5);
        settings.setValue("defaultPlayer/nextOffer", now - 1);
        DefaultPlayer expired(system);
        CHECK(settled(expired) && expired.offered());
        expired.dismiss(true);
        DefaultPlayer optedOut(system);
        CHECK(settled(optedOut) && !optedOut.offered() && optedOut.canChange() && requested.isEmpty());
        const auto expected = others;
        optedOut.makeDefault();
        CHECK(settled(optedOut) && requested == expected && optedOut.status() == "Yes");
        CHECK(!optedOut.canChange() && !optedOut.offered());
        settings.clear();
        DefaultPlayer alreadyDefault(system);
        CHECK(settled(alreadyDefault) && alreadyDefault.status() == "Yes" && !alreadyDefault.offered());
        others << types.first();
        alreadyDefault.refresh();
        CHECK(settled(alreadyDefault) && alreadyDefault.canChange() && !alreadyDefault.offered());
        DefaultPlayer::Completion finish;
        int attempts = 0;
        system.request = [&](const QStringList &, DefaultPlayer::Completion done) {
            ++attempts;
            finish = std::move(done);
        };
        DefaultPlayer declined(system);
        CHECK(settled(declined) && declined.offered());
        declined.makeDefault();
        declined.makeDefault();
        CHECK(attempts == 1 && !declined.canChange() && !declined.offered());
        finish(false);
        CHECK(settled(declined) && declined.canChange() && !declined.offered());
        settings.clear();
        system.opens = [](const QString &) { return std::nullopt; };
        DefaultPlayer unknown(system);
        CHECK(settled(unknown) && !unknown.offered() && !unknown.canChange());
    }
    // Audio is opt-in from Settings. It must not create, snooze or dismiss the video offer.
    settings.clear();
    QStringList audioChanges;
    DefaultPlayer audio({DefaultPlayer::Kind::Audio, WindowsIntegration::audioDefaults(),
        [&](const QString &type) { return type != ".flac" || audioChanges.contains(type); },
        [&](const QStringList &missing, DefaultPlayer::Completion done) {
            audioChanges = missing;
            done(true);
        }});
    CHECK(!audio.checking() && !audio.offered() && !audio.canChange());
    audio.refresh();
    CHECK(settled(audio) && !audio.offered() && audio.canChange() && audioChanges.isEmpty());
    audio.makeDefault();
    CHECK(settled(audio) && audio.status() == "Yes" && audioChanges == QStringList{".flac"});
    CHECK(settings.allKeys().isEmpty());
    if (emptyHistory()) return 1;
#ifdef Q_OS_UNIX
    // Exercise the shipped desktop entry and both command lines without a desktop session.
    settings.clear();
    QFile tool(dir.filePath("xdg-mime"));
    CHECK(tool.open(QIODevice::WriteOnly));
    tool.write(QByteArray(R"(#!/bin/sh
case "$*" in
    "query default video/mp4"|"query default video/webm")
        if test -f "$0.applied"; then echo player.desktop; else echo other.desktop; fi ;;
    "query default video/"*) echo player.desktop ;;
    "default player.desktop video/mp4 video/webm") touch "$0.applied" ;;
    "query default audio/"*)
        if test -f "$0.audio"; then echo player.desktop; else echo other.desktop; fi ;;
    "default player.desktop audio/mpeg audio/flac audio/ogg audio/mp4 audio/x-wav") touch "$0.audio" ;;
    *) exit 1 ;;
esac
)").replace("player.desktop", QFileInfo(app.arguments().at(1)).fileName().toUtf8()));
    tool.close();
    CHECK(tool.setPermissions(QFile::ReadOwner | QFile::ExeOwner));
    auto xdg = DefaultPlayer::xdgSystem(DefaultPlayer::Kind::Video, tool.fileName(), app.arguments().at(1));
    CHECK(xdg.types.size() == 5 && xdg.types.filter("video/") == xdg.types);
    DefaultPlayer linuxPlayer(xdg);
    CHECK(settled(linuxPlayer) && linuxPlayer.offered() && !QFile::exists(tool.fileName() + ".applied"));
    DefaultPlayer linuxAudio(DefaultPlayer::xdgSystem(DefaultPlayer::Kind::Audio, tool.fileName(), app.arguments().at(1)));
    linuxAudio.refresh();
    CHECK(settled(linuxAudio) && !linuxAudio.offered() && linuxAudio.canChange());
    linuxAudio.makeDefault();
    CHECK(settled(linuxAudio) && linuxAudio.status() == "Yes" && settings.allKeys().isEmpty());
    CHECK(linuxPlayer.offered() && !QFile::exists(tool.fileName() + ".applied"));
    linuxPlayer.makeDefault();
    CHECK(settled(linuxPlayer) && linuxPlayer.status() == "Yes" && !linuxPlayer.offered());
#endif
}
