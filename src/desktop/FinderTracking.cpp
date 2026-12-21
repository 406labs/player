#include "FinderTracking.h"
#include "Playback.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QSettings>
#include <iterator>
#if defined(Q_OS_MACOS) || defined(Q_OS_LINUX)
#include "FinderTags.h"
#endif
#ifdef Q_OS_LINUX
#include <QDBusConnection>
#include <QDBusMessage>
#endif

// Messages name Finder only where Finder is the file manager.
#ifdef Q_OS_LINUX
static constexpr bool finder = false;
#else
static constexpr bool finder = true;
#endif

// Only KDE's file manager shows freedesktop tags and comments; GNOME Files has no tags.
bool FinderTracking::offered() {
#ifdef Q_OS_MACOS
    return true;
#elif defined(Q_OS_LINUX)
    return qEnvironmentVariable("XDG_CURRENT_DESKTOP").split(':').contains("KDE", Qt::CaseInsensitive);
#else
    return false;
#endif
}

// Dolphin doesn't watch an open tags:/ view, so it keeps listing the old file after the
// tag moves. KDirNotify makes it list again. Baloo indexes the move a moment later, so the
// view is refreshed now and twice more, in case the first listing still read the old index.
static constexpr int refreshDelays[] = {3000, 10000};

static void refreshTagView() {
#ifdef Q_OS_LINUX
    auto signal = QDBusMessage::createSignal("/", "org.kde.KDirNotify", "FilesAdded");
    signal << QString("tags:/last-seen");
    QDBusConnection::sessionBus().send(signal);
#endif
}

FinderTracking::FinderTracking(Playback &player, bool headless) : player(player) {
    supported = !headless && offered();
    if (!supported) return;
    refresh.setSingleShot(true);
    connect(&refresh, &QTimer::timeout, this, [this] {
        refreshTagView();
        if (++refreshes < int(std::size(refreshDelays))) refresh.start(refreshDelays[refreshes]);
    });
    // The later refreshes die with Player, so quitting sends one more at once.
    connect(qApp, &QCoreApplication::aboutToQuit, this, [this] {
        if (!refresh.isActive()) return;
        refresh.stop();
        refreshTagView();
#ifdef Q_OS_LINUX
        // Messages leave in order, so one quick reply means the refresh left before Player exits.
        QDBusConnection::sessionBus().call(QDBusMessage::createMethodCall("org.freedesktop.DBus", "/org/freedesktop/DBus",
                                                                          "org.freedesktop.DBus", "GetId"), QDBus::Block, 250);
#endif
    });
    queue.setMaxThreadCount(1);
    QSettings settings;
    tags = settings.value("finder/tags", false).toBool();
    comments = settings.value("finder/comments", false).toBool();
    color = qBound(0, settings.value("finder/color", 4).toInt(), 7);
    connect(this, &FinderTracking::tagsChanged, this, [this] {
        ++tagGeneration;
        QSettings().setValue("finder/tags", tags);
        QSettings().setValue("finder/color", color);
        report(true, {});
        mark();
    });
    connect(this, &FinderTracking::commentsChanged, this, [this] {
        ++commentGeneration;
        pending.reset();
        QSettings().setValue("finder/comments", comments);
        report(false, {});
        if (comments && this->player.loaded) this->player.save();
    });
    connect(&player, &Playback::mediaReady, this, &FinderTracking::mark);
    connect(&player, &Playback::progressSaved, this, &FinderTracking::progress);
}

FinderTracking::~FinderTracking() {
    quitting = true;
    queue.waitForDone();
}

void FinderTracking::report(bool tagError, QString message, bool overlay) {
    auto &current = tagError ? tagWarning : commentWarning;
    const bool fresh = current != message;
    current = message;
    const auto latest = commentWarning.isEmpty() ? tagWarning : commentWarning;
    if (latest != warning) {
        warning = latest;
        emit warningChanged();
    }
    if (overlay && fresh && !message.isEmpty()) emit player.indicatorRequested("folder", message, -1);
}

void FinderTracking::mark() {
#if defined(Q_OS_MACOS) || defined(Q_OS_LINUX)
    if (!tags || !player.loaded) return;
    const auto generation = tagGeneration.load();
    queue.start([this, generation, path = player.mediaPath(), selected = color] {
        if (tagGeneration != generation) return;
        bool tagged = false;
        const bool ok = FinderTags::mark(path, selected, &tagged);
        QMetaObject::invokeMethod(this, [this, generation, ok, tagged] {
            if (tagGeneration != generation) return;
            report(true, ok ? QString() : finder ? tr("Could not update all Finder tags in this folder.")
                                                   : tr("Could not update all file tags in this folder."));
            // A sibling that couldn't be read still leaves the tag on this file, so the view needs it.
            if (!tagged || finder) return;
            // Restarting the timer folds quick N and P presses into one round of refreshes.
            refreshTagView();
            refreshes = 0;
            refresh.start(refreshDelays[0]);
        });
    });
#endif
}

void FinderTracking::progress(const QString &path, int percent) {
    if (!comments || percent < 1) return;
    if (!pending || pending->path != path) {
        pending = std::make_shared<PendingComment>();
        pending->path = path;
    }
    pending->percent = percent;
    // A waiting write picks up the newest percentage, so a slow Finder can't build a backlog.
    if (pending->queued.exchange(true)) return;
    const auto generation = commentGeneration.load();
    queue.start([this, path, generation, comment = pending] {
        comment->queued = false;
        const int percent = comment->percent;
        if (commentGeneration != generation) return;
        if (lastGeneration != generation) {
            lastGeneration = generation;
            denied = false;
            lastPath.clear();
        }
        if (denied || (lastPath == path && lastPercent == percent)) return;
#ifdef Q_OS_LINUX
        const bool ok = FinderTags::comment(path, percent), blocked = false;
#else
        QFile script(":/FinderProgress.applescript");
        QProcess writer;
        if (script.open(QFile::ReadOnly))
            writer.start("/usr/bin/osascript", {"-e", QString::fromUtf8(script.readAll()), path, QString::number(percent) + "%"});
        const bool started = writer.waitForStarted();
        // Finder can take most of a minute to answer on a busy Mac. Don't hold up quitting for that long.
        QElapsedTimer elapsed;
        elapsed.start();
        while (writer.state() != QProcess::NotRunning && elapsed.elapsed() < (quitting ? 8000 : 90000))
            writer.waitForFinished(250);
        const bool finished = started && writer.state() == QProcess::NotRunning;
        if (writer.state() != QProcess::NotRunning) { writer.kill(); writer.waitForFinished(500); }
        const bool ok = finished && writer.exitStatus() == QProcess::NormalExit && writer.exitCode() == 0;
        const bool blocked = writer.readAllStandardError().contains("-1743");
        if (blocked) denied = true;
#endif
        if (ok) { lastPath = path; lastPercent = percent; }
        QMetaObject::invokeMethod(this, [this, generation, ok, blocked] {
            if (commentGeneration != generation) return;
            // Only a missing permission needs the viewer. Other failures retry at
            // the next checkpoint, so they stay in Settings instead of over the video.
            report(false, ok ? QString() : blocked ? tr("Allow Player to control Finder in Automation settings.")
                                                    : finder ? tr("Could not save the Finder comment. Playback progress is saved locally.")
                                                             : tr("Could not save the file comment. Playback progress is saved locally."), blocked);
        });
    });
}
