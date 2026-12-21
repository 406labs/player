#include "DesktopMenus.h"
#include "Playback.h"
#include <QFileOpenEvent>
#include <QKeyEvent>
#include <QMenuBar>
#include <QMenu>
#include <QQmlComponent>
#include <QQmlEngine>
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

DesktopMenus::DesktopMenus(QQuickWindow &window, QQuickItem &root, Playback &player) {
#ifndef Q_OS_MACOS
    Q_UNUSED(player)
    // Elsewhere the window draws its own bar, styled like the player's other
    // menus. It hides in full screen and Picture in Picture.
    QQmlComponent component(qmlEngine(&root), QUrl("qrc:/MenuStrip.qml"));
    bar.reset(qobject_cast<QQuickItem *>(component.createWithInitialProperties(
        {{"player", QVariant::fromValue<QObject *>(&root)}})));
    if (!bar) {
        qWarning().noquote() << component.errorString();
        return;
    }
    bar->setParentItem(window.contentItem());
    // Alt on its own has no shortcut, so watch the window's keys for it.
    qApp->installEventFilter(this);
#else
    // macOS owns the global menu bar.
    native = std::make_unique<QMenuBar>();
    auto menu = [this](const QString &title) { return native->addMenu(title); };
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
    auto *file = menu(tr("&File"));
    gated(file, file->addAction(tr("Open File…"), &player, &Playback::chooseFile), "canOpenMenu");
    gated(file, file->addAction(tr("Open Subtitle File…"), &player, &Playback::chooseSubtitles), "canControl");
    gated(file, file->addAction(tr("Find Subtitles Online…"), invoke("openDownloads")), "canControl");
    file->addSeparator();
    auto *clip = gated(file, file->addAction(tr("Export Clip…"), invoke("toggleClipEditor")), "canEditClip");
    connect(file, &QMenu::aboutToShow, clip, [clip, &root] {
        clip->setText(root.property("clipEditing").toBool() ? tr("Close Clip Editor") : tr("Export Clip…"));
    });
    gated(file, file->addAction(tr("Playback History"), &player, &Playback::showHistory), "canControl");
    file->addSeparator();
    auto *settings = file->addAction(tr("Settings…"), [&root] {
        if (root.property("canOpenMenu").toBool()) QMetaObject::invokeMethod(&root, "openSettings");
    });
    settings->setMenuRole(QAction::PreferencesRole);
    auto *closeWindow = file->addAction(tr("Close Window"), [&window, &root] {
        auto *focused = qobject_cast<QQuickWindow *>(QGuiApplication::focusWindow());
        if (focused == &window && root.property("settingsOpen").toBool()) {
            QMetaObject::invokeMethod(&root, "closeSettings");
            return;
        }
        if (!focused || (focused == &window && root.property("modalOpen").toBool())) return;
        focused->close();
    });
    // One native menu binding serves both the player and its secondary windows.
    closeWindow->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_W));
    closeWindow->setShortcutContext(Qt::ApplicationShortcut);
    closeWindow->setAutoRepeat(false);
    file->addAction(tr("Quit"), qApp, &QApplication::quit)->setMenuRole(QAction::QuitRole);

    auto *edit = menu(tr("&Edit"));
    auto textAction = [edit](const QString &title, const char *method) {
        auto *action = edit->addAction(title, [method] {
            auto *focus = QGuiApplication::focusObject();
            if (focus && focus->metaObject()->indexOfMethod((QByteArray(method) + "()").constData()) >= 0)
                QMetaObject::invokeMethod(focus, method);
        });
        connect(edit, &QMenu::aboutToShow, action, [action, method] {
            auto *focus = QGuiApplication::focusObject();
            action->setEnabled(focus && focus->metaObject()->indexOfMethod((QByteArray(method) + "()").constData()) >= 0);
        });
    };
    textAction(tr("Undo"), "undo");
    textAction(tr("Redo"), "redo");
    edit->addSeparator();
    textAction(tr("Cut"), "cut");
    textAction(tr("Copy"), "copy");
    textAction(tr("Paste"), "paste");
    textAction(tr("Select All"), "selectAll");

    auto *play = menu(tr("&Playback"));
    auto *toggle = play->addAction(tr("Play"), &player, &Playback::togglePause);
    play->addAction(tr("Back 10 Seconds"), [&player] { player.skip(-10); });
    play->addAction(tr("Forward 10 Seconds"), [&player] { player.skip(10); });
    play->addAction(tr("Previous Frame"), [&player] { player.navigation.frame(-1); });
    play->addAction(tr("Next Frame"), [&player] { player.navigation.frame(1); });
    play->addSeparator();
    auto *prev = play->addAction(tr("Previous File"), [&player] { player.stepEpisode(-1); });
    auto *next = play->addAction(tr("Next File"), [&player] { player.stepEpisode(1); });
    play->addAction(tr("Jump to Time, Chapters and Bookmarks…"), invoke("jumpToTime"));
    play->addAction(tr("Add Bookmark"), &player.navigation, &Navigation::markCurrent);
    play->addSeparator();
    auto *mute = play->addAction(tr("Mute"), &player, &Playback::toggleMute);
    play->addAction(tr("Next Audio Track"), [&player] { player.cycleTrack(true); });
    play->addAction(tr("Next Subtitle Track"), [&player] { player.cycleTrack(false); });
    connect(play, &QMenu::aboutToShow, this, [=, &root, &player] {
        for (auto *action : play->actions()) action->setEnabled(root.property("canControl").toBool());
        toggle->setText(player.paused || !player.loaded ? tr("Play") : tr("Pause"));
        mute->setText(player.volume() ? tr("Mute") : tr("Unmute"));
        prev->setEnabled(root.property("canStep").toBool() && player.hasPrevious());
        next->setEnabled(root.property("canStep").toBool() && player.hasNext());
    });

    auto *view = menu(tr("&View"));
    auto *ratios = view->addMenu(tr("Aspect Ratio"));
    for (int i = 0; i < player.aspectRatios.size(); ++i) {
        auto *action = ratios->addAction(player.aspectRatios[i], [&player, i] { player.chooseAspect(i); });
        action->setCheckable(true);
    }
    auto *episodes = view->addAction(tr("Episodes"), [&root] {
        root.setProperty("showEpisodes", !root.property("showEpisodes").toBool());
    });
    auto *sync = view->addAction(tr("Visual Subtitle Sync"), invoke("toggleVisualSync"));
    auto *audioSync = view->addAction(tr("Audio Sync"), invoke("toggleAudioSync"));
    auto *floating = view->addAction(tr("Picture in Picture"), invoke("toggleCompact"));
    auto *full = view->addAction(tr("Full Screen"), invoke("toggleFullscreen"));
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
        floating->setText(player.audioOnly() ? tr("Mini Player") : tr("Picture in Picture"));
        floating->setChecked(compact);
        floating->setEnabled(active && (player.hasVideo || player.audioOnly()));
        full->setChecked(root.property("fullscreen").toBool());
        full->setEnabled(active && !compact);
    });
    auto *help = menu(tr("&Help"));
    // Both commands open a Settings page, so they also work while Settings is the dialog in the way.
    const auto available = [&root] { return root.property("canOpenMenu").toBool() || root.property("settingsOpen").toBool(); };
    auto *about = help->addAction(tr("About Player"), [&root, available] {
        if (available()) QMetaObject::invokeMethod(&root, "openAbout");
    });
    auto *updates = help->addAction(tr("Check for Updates…"), [&root, available] {
        if (available()) QMetaObject::invokeMethod(&root, "checkUpdates");
    });
    about->setMenuRole(QAction::AboutRole);
    updates->setMenuRole(QAction::ApplicationSpecificRole);
    gated(help, help->addAction(tr("What’s New in Player"), invoke("openWhatsNew")), "canOpenMenu");
    gated(help, help->addAction(tr("Keyboard Shortcuts"), invoke("openShortcuts")), "canOpenMenu");
#endif
}

bool DesktopMenus::eventFilter(QObject *watched, QEvent *event) {
    if (!bar) return QObject::eventFilter(watched, event);
    switch (event->type()) {
    case QEvent::KeyPress:
    case QEvent::KeyRelease: {
        // Key events reach the window first, then its items.
        if (watched != bar->window()) break;
        const auto *key = static_cast<QKeyEvent *>(event);
        if (key->isAutoRepeat()) break;
        const bool alt = key->key() == Qt::Key_Alt;
        if (event->type() == QEvent::KeyPress) altAlone = alt && !(key->modifiers() & ~Qt::AltModifier);
        else if (alt && altAlone) {
            altAlone = false;
            QMetaObject::invokeMethod(bar.get(), "toggle");
        }
        break;
    }
    // Alt held for a click or for switching windows doesn't count.
    case QEvent::MouseButtonPress:
    case QEvent::Wheel:
    case QEvent::FocusOut:
    case QEvent::WindowDeactivate:
        altAlone = false;
        break;
    default: break;
    }
    return QObject::eventFilter(watched, event);
}
