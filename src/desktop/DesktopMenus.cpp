#include "DesktopMenus.h"
#include "Playback.h"
#include "MenuBarStrip.h"
#include <QFileOpenEvent>
#include <QMenuBar>
#include <QMenu>
#include <QQuickItem>
#include <QQuickWindow>

void PlayerApplication::open(const QUrl &url, const QString &activation) {
    if (!player || !target) {
        if (url.isValid()) pending = url;
        return;
    }
    if (url.isValid()) player->openDroppedFile(url);
    if (target->visibility() == QWindow::Minimized) target->showNormal();
    target->raise();
    // Qt's Wayland plugin activates with this variable's token, then clears it.
    if (!activation.isEmpty() && platformName().startsWith("wayland"))
        qputenv("XDG_ACTIVATION_TOKEN", activation.toUtf8());
    target->requestActivate();
}

void PlayerApplication::attach(Playback &playback, QQuickWindow &window) {
    player = &playback;
    target = &window;
    if (pending.isValid()) open(pending);
    pending.clear();
}

bool PlayerApplication::event(QEvent *event) {
    if (event->type() == QEvent::FileOpen) {
        const auto url = static_cast<QFileOpenEvent *>(event)->url();
        if (url.isLocalFile()) {
            open(url);
            event->accept();
            return true;
        }
    }
    return QApplication::event(event);
}

DesktopMenus::~DesktopMenus() = default;

QQuickItem *DesktopMenus::strip() const { return bar ? bar->item() : nullptr; }

DesktopMenus::DesktopMenus(QQuickWindow &window, QQuickItem &root, Playback &player) {
#ifdef Q_OS_MACOS
    // macOS owns the global menu bar.
    native = std::make_unique<QMenuBar>();
    auto menu = [this](const QString &title) { return native->addMenu(title); };
    // Its menus show the shortcuts that carry a key sequence, and the player handles the rest.
    const auto keys = [](QAction *, const QString &) {};
#else
    auto menu = [this](const QString &title) {
        menus.push_back(std::make_unique<QMenu>(title));
        return menus.back().get();
    };
    // The player handles its keys itself, so the menus only name them, after a tab as
    // Qt does for a shortcut.
    const auto keys = [](QAction *action, const QString &keys) { action->setProperty("keys", keys); };
#endif
    // Sets the title of a command whose title changes, keeping its keys.
    const auto title = [](QAction *action, const QString &text) {
        const auto keys = action->property("keys").toString();
        action->setText(keys.isEmpty() ? text : text + '\t' + keys);
    };
    auto add = [&](QMenu *menu, const QString &text, const QString &shortcut, auto &&...slot) {
        auto *action = menu->addAction(text, slot...);
        keys(action, shortcut);
        title(action, text);
        return action;
    };
    auto invoke = [&root](const char *name) {
        return [&root, name] { QMetaObject::invokeMethod(&root, name); };
    };
    // Reuse QML's modal and text-editing guards.
    auto gated = [&root](QMenu *menu, QAction *action, const char *property) {
        connect(menu, &QMenu::aboutToShow, action, [&root, action, property] {
            action->setEnabled(root.property(property).toBool());
        });
        return action;
    };
    const QString primary = tr("Ctrl+");
    auto *file = menu(tr("&File"));
    gated(file, add(file, tr("Open File…"), primary + "O", &player, &Playback::chooseFile), "canOpenMenu");
    gated(file, add(file, tr("Open Subtitle File…"), primary + "Shift+O", &player, &Playback::chooseSubtitles), "canControl");
    gated(file, add(file, tr("Find Subtitles Online…"), primary + "Shift+D", invoke("openDownloads")), "canControl");
    file->addSeparator();
    gated(file, add(file, tr("Save Screenshot"), "C", invoke("saveScreenshot")), "canSaveScreenshot");
    auto *clip = gated(file, add(file, tr("Export Clip…"), primary + "Alt+E", invoke("toggleClipEditor")), "canEditClip");
    connect(file, &QMenu::aboutToShow, clip, [clip, &root, title] {
        title(clip, root.property("clipEditing").toBool() ? tr("Close Clip Editor") : tr("Export Clip…"));
    });
    gated(file, add(file, tr("Playback History"), primary + "Shift+H", &player, &Playback::showHistory), "canControl");
    file->addSeparator();
    auto *settings = add(file, tr("Settings…"), primary + ",", [&root] {
        if (root.property("canOpenMenu").toBool()) QMetaObject::invokeMethod(&root, "openSettings");
    });
    settings->setMenuRole(QAction::PreferencesRole);
    auto *closeWindow = add(file, tr("Close Window"), primary + "W", [&window, &root] {
        auto *focused = qobject_cast<QQuickWindow *>(QGuiApplication::focusWindow());
#ifndef Q_OS_MACOS
        // The menu's popup can still own focus on other desktops.
        if (!focused) focused = &window;
#endif
        if (focused == &window && root.property("settingsOpen").toBool()) {
            QMetaObject::invokeMethod(&root, "closeSettings");
            return;
        }
        if (!focused || (focused == &window && root.property("modalOpen").toBool())) return;
        focused->close();
    });
#ifdef Q_OS_MACOS
    // One native menu binding serves both the player and its secondary windows.
    closeWindow->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_W));
    closeWindow->setShortcutContext(Qt::ApplicationShortcut);
#endif
    closeWindow->setAutoRepeat(false);
    add(file, tr("Quit"), primary + "Q", qApp, &QApplication::quit)->setMenuRole(QAction::QuitRole);

    auto *edit = menu(tr("&Edit"));
    // The text field that had the keys when the menu opened. A menu in the window can
    // take the focus while it is open.
    auto target = std::make_shared<QPointer<QObject>>();
    connect(edit, &QMenu::aboutToShow, this, [target] { *target = QGuiApplication::focusObject(); });
    const auto handles = [](QObject *focus, const char *method) {
        return focus && focus->metaObject()->indexOfMethod((QByteArray(method) + "()").constData()) >= 0;
    };
    auto textAction = [&, edit, target, handles](const QString &text, const QString &shortcut, const char *method) {
        auto *action = add(edit, text, shortcut, [target, handles, method] {
            if (handles(*target, method)) QMetaObject::invokeMethod(*target, method);
        });
        connect(edit, &QMenu::aboutToShow, action, [action, target, handles, method] {
            action->setEnabled(handles(*target, method));
        });
    };
    textAction(tr("Undo"), primary + "Z", "undo");
    textAction(tr("Redo"), primary + "Shift+Z", "redo");
    edit->addSeparator();
    textAction(tr("Cut"), primary + "X", "cut");
    textAction(tr("Copy"), primary + "C", "copy");
    textAction(tr("Paste"), primary + "V", "paste");
    textAction(tr("Select All"), primary + "A", "selectAll");

    auto *play = menu(tr("&Playback"));
    auto *toggle = add(play, tr("Play"), tr("Space"), &player, &Playback::togglePause);
    add(play, tr("Back 10 Seconds"), "←", [&player] { player.skip(-10); });
    add(play, tr("Forward 10 Seconds"), "→", [&player] { player.skip(10); });
    add(play, tr("Previous Frame"), ",", [&player] { player.navigation.frame(-1); });
    add(play, tr("Next Frame"), ".", [&player] { player.navigation.frame(1); });
    auto *speed = play->addMenu(tr("Playback Speed"));
    add(speed, tr("Slower (−1×)"), "Alt+↓", [&player] { player.adjustSpeed(-1, false); });
    add(speed, tr("Faster (+1×)"), "Alt+↑", [&player] { player.adjustSpeed(1, false); });
    add(speed, tr("Slower (−0.1×)"), "Alt+Shift+↓", [&player] { player.adjustSpeed(-1, true); });
    add(speed, tr("Faster (+0.1×)"), "Alt+Shift+↑", [&player] { player.adjustSpeed(1, true); });
    speed->addSeparator();
    add(speed, tr("Normal Speed (1.000×)"), tr("Alt+Backspace"), [&player] { player.setSpeed(1); });
    play->addSeparator();
    auto *prev = add(play, tr("Previous File"), "P", [&player] { player.stepEpisode(-1); });
    auto *next = add(play, tr("Next File"), "N", [&player] { player.stepEpisode(1); });
    add(play, tr("Jump to Time, Chapters and Bookmarks…"), primary + "J", invoke("jumpToTime"));
    add(play, tr("Add Bookmark"), "B", &player.navigation, &Navigation::markCurrent);
    play->addSeparator();
    auto *mute = add(play, tr("Mute"), "M", &player, &Playback::toggleMute);
    add(play, tr("Next Audio Track"), "A", [&player] { player.cycleTrack(true); });
    add(play, tr("Next Subtitle Track"), "S", [&player] { player.cycleTrack(false); });
    connect(play, &QMenu::aboutToShow, this, [=, &root, &player] {
        for (auto *action : play->actions()) action->setEnabled(root.property("canControl").toBool());
        title(toggle, player.paused || !player.loaded ? tr("Play") : tr("Pause"));
        speed->setTitle(tr("Playback Speed · %1").arg(player.speedText()));
        title(mute, player.volume() ? tr("Mute") : tr("Unmute"));
        prev->setEnabled(root.property("canStep").toBool() && player.hasPrevious());
        next->setEnabled(root.property("canStep").toBool() && player.hasNext());
    });

    auto *view = menu(tr("&View"));
    auto *ratios = view->addMenu(tr("Aspect Ratio"));
    for (int i = 0; i < player.aspectRatios.size(); ++i) {
        auto *action = ratios->addAction(player.aspectRatios[i], [&player, i] { player.chooseAspect(i); });
        action->setCheckable(true);
    }
    auto *episodes = add(view, tr("Episodes"), primary + "E", [&root] {
        root.setProperty("showEpisodes", !root.property("showEpisodes").toBool());
    });
    auto *sync = add(view, tr("Visual Subtitle Sync"), primary + "S", invoke("toggleVisualSync"));
    auto *audioSync = add(view, tr("Audio Sync"), QString(), invoke("toggleAudioSync"));
    auto *floating = add(view, tr("Picture in Picture"), primary + "Alt+P", invoke("toggleCompact"));
    auto *full = add(view, tr("Full Screen"), "F", invoke("toggleFullscreen"));
    for (auto *action : {episodes, sync, audioSync, floating, full}) action->setCheckable(true);
    connect(view, &QMenu::aboutToShow, this, [=, &root, &player] {
        const bool active = root.property("canControl").toBool();
        const bool compact = root.property("compact").toBool();
        ratios->setEnabled(active && player.hasVideo);
        const auto choices = ratios->actions();
        for (int i = 0; i < choices.size(); ++i) choices[i]->setChecked(i == player.aspectIndex);
        episodes->setChecked(root.property("showEpisodes").toBool());
        episodes->setEnabled(active && !compact);
        sync->setChecked(root.property("visualSyncOpen").toBool());
        sync->setEnabled(root.property("canToggleSync").toBool());
        audioSync->setChecked(root.property("audioSyncOpen").toBool());
        audioSync->setEnabled(root.property("canSyncAudio").toBool());
        title(floating, player.audioOnly() ? tr("Mini Player") : tr("Picture in Picture"));
        floating->setChecked(compact);
        floating->setEnabled(active && (player.hasVideo || player.audioOnly()));
        full->setChecked(root.property("fullscreen").toBool());
        full->setEnabled(active && !compact);
    });
    auto *help = menu(tr("&Help"));
    // Both commands open a Settings page, so they also work while Settings is the dialog in the way.
    const auto available = [&root] { return root.property("canOpenMenu").toBool() || root.property("settingsOpen").toBool(); };
    auto *about = add(help, tr("About Player"), QString(), [&root, available] {
        if (available()) QMetaObject::invokeMethod(&root, "openAbout");
    });
    auto *updates = add(help, tr("Check for Updates…"), QString(), [&root, available] {
        if (available()) QMetaObject::invokeMethod(&root, "checkUpdates");
    });
#ifdef Q_OS_MACOS
    about->setMenuRole(QAction::AboutRole);
    updates->setMenuRole(QAction::ApplicationSpecificRole);
#else
    gated(help, about, "canOpenMenu");
    gated(help, updates, "canOpenMenu");
#endif
    gated(help, add(help, tr("What’s New in Player"), QString(), invoke("openWhatsNew")), "canOpenMenu");
    gated(help, add(help, tr("Keyboard Shortcuts"), primary + "/", invoke("openShortcuts")), "canOpenMenu");
#ifndef Q_OS_MACOS
    QList<QMenu *> titles;
    for (const auto &each : menus) titles.append(each.get());
    bar = std::make_unique<MenuBarStrip>(window, root, titles);
#endif
}
