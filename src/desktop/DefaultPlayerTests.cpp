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
