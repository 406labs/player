#include "DesktopMenus.h"
#include "Playback.h"
#include "MenuBarStrip.h"
#include "EditCommands.h"
#include <QActionGroup>
#include <QFileOpenEvent>
#include <QMenuBar>
#include <QMenu>
#include <QQuickItem>
#include <QQuickWindow>
#ifdef Q_OS_MACOS
#include "macos/MenuKeys.h"
#endif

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
    if (event->type() == QEvent::Quit && beforeQuit) beforeQuit();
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
    // Qt would turn keys after a tab into a native shortcut, so showMenuKeys names them instead.
    const auto title = [](QAction *action, const QString &text) { action->setText(text); };
#else
    auto menu = [this](const QString &title) {
        menus.push_back(std::make_unique<QMenu>(title));
        return menus.back().get();
    };
    // Sets the title of a command, with its keys after a tab as Qt does for a shortcut.
    const auto title = [](QAction *action, const QString &text) {
        const auto keys = action->property("keys").toString();
        action->setText(keys.isEmpty() ? text : text + '\t' + keys);
    };
#endif
    // The player handles its keys itself, so the menus only name them.
    const auto keys = [](QAction *action, const QString &keys) { action->setProperty("keys", keys); };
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
    auto *create = file->addMenu(tr("Create Subtitles"));
    auto *forVideo = gated(file, add(create, tr("For This Video…"), {}, invoke("openCreation")), "canCreateSubtitles");
    auto *forFiles = gated(file, add(create, tr("For Files…"), {}, invoke("createForFiles")), "canOpenMenu");
    connect(file, &QMenu::aboutToShow, create, [create, forVideo, forFiles] {
        create->menuAction()->setEnabled(forVideo->isEnabled() || forFiles->isEnabled());
    });
    file->addSeparator();
    gated(file, add(file, tr("Save Screenshot"), "C", invoke("saveScreenshot")), "canSaveScreenshot");
    // Each range exports straight to the clips folder in a format the file offers. Custom opens the editor.
    auto *clips = file->addMenu(tr("Export Clip"));
    connect(file, &QMenu::aboutToShow, clips, [clips, &root] {
        clips->menuAction()->setEnabled(root.property("canEditClip").toBool());
    });
    connect(clips, &QMenu::aboutToShow, clips, [clips, &root, keys, title, custom = primary + "Alt+E"] {
        clips->clear();
        const auto formats = root.property("clipFormats").toList();
        const bool ready = root.property("canQuickClip").toBool();
        const auto range = [&](const QString &text, const QString &name, bool enabled) {
            auto *menu = clips->addMenu(text);
            menu->setEnabled(enabled);
            for (const auto &value : formats) {
                const auto format = value.toMap();
                menu->addAction(format.value("title").toString(), [&root, name, mode = format.value("mode")] {
                    QMetaObject::invokeMethod(&root, "quickClip", Q_ARG(QVariant, name), Q_ARG(QVariant, mode));
                });
            }
        };
        range(tr("Current Subtitle Line"), "line", ready);
        range(tr("Last 10 Seconds"), "last10", ready);
        range(tr("Last 20 Seconds"), "last20", ready);
        range(tr("Last 60 Seconds"), "last60", ready);
        range(tr("Between Bookmarks"), "bookmarks", root.property("canClipBookmarks").toBool());
        clips->addSeparator();
        auto *editor = clips->addAction(QString(), [&root] { QMetaObject::invokeMethod(&root, "toggleClipEditor"); });
        keys(editor, custom);
        title(editor, root.property("clipEditing").toBool() ? tr("Close Clip Editor") : tr("Custom…"));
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
    // The window's own bar remembers the field that had the keys before its menu took
    // them. The macOS menu bar never takes them, so the field is the one in focus.
    addEditCommands(*edit, [this] { return bar ? bar->editTarget() : QGuiApplication::focusObject(); },
                    [&add, edit](const QString &text, const QString &keys, std::function<void()> run) {
                        return add(edit, text, keys, std::move(run));
                    });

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
    auto *sleepMenu = play->addMenu(tr("Sleep Timer"));
    auto *sleepChoices = new QActionGroup(sleepMenu);
    for (int i = 0; i < player.sleep.options().size(); ++i) {
        auto *action = sleepMenu->addAction(player.sleep.options()[i], &player.sleep, [&player, i] { player.sleep.choose(i); });
        action->setCheckable(true);
        sleepChoices->addAction(action);
    }
    // What is left is a snapshot taken as the menu opens.
    connect(sleepMenu, &QMenu::aboutToShow, this, [sleepMenu, &player] {
        const auto choices = sleepMenu->actions();
        for (int i = 0; i < choices.size(); ++i) {
            choices[i]->setText(player.sleep.label(i));
            choices[i]->setChecked(i == player.sleep.choice());
        }
    });
    play->addSeparator();
    auto *prev = add(play, tr("Previous File"), "P", [&player] { player.stepEpisode(-1); });
    auto *next = add(play, tr("Next File"), "N", [&player] { player.stepEpisode(1); });
    add(play, tr("Jump to Time, Chapters and Bookmarks…"), primary + "J", invoke("jumpToTime"));
    add(play, tr("Add Bookmark"), "B", &player.navigation, &Navigation::markCurrent);
    auto *loop = add(play, tr("Mark Loop Start"), "L", &player.abLoop, &ABLoop::cycle);
    play->addSeparator();
    auto *mute = add(play, tr("Mute"), "M", &player, &Playback::toggleMute);
    add(play, tr("Next Audio Track"), "A", [&player] { player.cycleTrack(true); });
    add(play, tr("Next Subtitle Track"), "S", [&player] { player.cycleTrack(false); });
    connect(play, &QMenu::aboutToShow, this, [=, &root, &player] {
        for (auto *action : play->actions()) action->setEnabled(root.property("canControl").toBool());
        title(toggle, player.paused || !player.loaded ? tr("Play") : tr("Pause"));
        speed->setTitle(tr("Playback Speed · %1").arg(player.speedText()));
        const auto left = player.sleep.remaining();
        sleepMenu->setTitle(left.isEmpty() ? tr("Sleep Timer") : tr("Sleep Timer · %1").arg(left));
        title(mute, player.volume() ? tr("Mute") : tr("Unmute"));
        title(loop, player.abLoop.looping() ? tr("Clear Loop") : player.abLoop.pending() ? tr("Mark Loop End") : tr("Mark Loop Start"));
        loop->setEnabled(root.property("canControl").toBool() && !root.property("clipEditing").toBool());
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
#ifdef Q_OS_MACOS
    // Connected last, once each menu has set its titles.
    for (auto *each : native->findChildren<QMenu *>()) showMenuKeys(*each);
#else
    QList<QMenu *> titles;
    for (const auto &each : menus) titles.append(each.get());
    bar = std::make_unique<MenuBarStrip>(window, root, titles);
#endif
}
