#include "FinderTracking.h"
#include "Playback.h"
#include <QFile>
#include <QSettings>
#ifdef Q_OS_MACOS
#include "FinderTags.h"
#endif

FinderTracking::FinderTracking(Playback &player, bool headless) : player(player) {
#ifdef Q_OS_MACOS
    supported = !headless;
#endif
    if (!supported) return;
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
        QSettings().setValue("finder/comments", comments);
        report(false, {});
        if (comments && this->player.loaded) this->player.save();
    });
    connect(&player, &Playback::mediaReady, this, &FinderTracking::mark);
    connect(&player, &Playback::progressSaved, this, &FinderTracking::progress);
}

FinderTracking::~FinderTracking() { queue.waitForDone(); }

void FinderTracking::report(bool tagError, QString message) {
    (tagError ? tagWarning : commentWarning) = message;
    const auto latest = commentWarning.isEmpty() ? tagWarning : commentWarning;
    if (latest != warning) {
        warning = latest;
        emit warningChanged();
        if (!warning.isEmpty()) emit player.indicatorRequested("folder", warning, -1);
    }
}

void FinderTracking::mark() {
#ifdef Q_OS_MACOS
    if (!tags || !player.loaded) return;
    const auto generation = tagGeneration.load();
    queue.start([this, generation, path = player.mediaPath(), selected = color] {
        if (tagGeneration != generation) return;
        const bool ok = FinderTags::mark(path, selected);
        QMetaObject::invokeMethod(this, [this, generation, ok] {
            if (tagGeneration == generation)
                report(true, ok ? QString() : tr("Could not update all Finder tags in this folder."));
        });
    });
#endif
}

void FinderTracking::progress(const QString &path, int percent) {
    if (!comments || percent < 1) return;
    const auto generation = commentGeneration.load();
    queue.start([this, path, generation, percent] {
        if (commentGeneration != generation) return;
        if (lastGeneration != generation) {
            lastGeneration = generation;
            denied = false;
            lastPath.clear();
        }
        if (denied || (lastPath == path && lastPercent == percent)) return;
        QFile script(":/FinderProgress.applescript");
        QProcess writer;
        if (script.open(QFile::ReadOnly))
            writer.start("/usr/bin/osascript", {"-e", QString::fromUtf8(script.readAll()), path, QString::number(percent) + "%"});
        bool ok = writer.waitForFinished(8000) && writer.exitStatus() == QProcess::NormalExit && writer.exitCode() == 0;
        if (writer.state() != QProcess::NotRunning) { writer.kill(); writer.waitForFinished(500); }
        const bool blocked = writer.readAllStandardError().contains("-1743");
        if (blocked) denied = true;
        if (ok) { lastPath = path; lastPercent = percent; }
        QMetaObject::invokeMethod(this, [this, generation, ok, blocked] {
            if (commentGeneration != generation) return;
            report(false, ok ? QString() : blocked ? tr("Allow Player Qt to control Finder in Automation settings.")
                                                    : tr("Could not save the Finder comment. Playback progress is saved locally."));
        });
    });
}
