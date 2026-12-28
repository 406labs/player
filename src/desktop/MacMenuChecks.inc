        {
            // Every command in the Mac menus and the shortcut it shows. A new command goes here with its keys.
            DesktopMenus desktop(window, root, player);
            const auto menu = [](const QString &name) -> QMenu * {
                for (auto *widget : QApplication::allWidgets())
                    if (auto *menu = qobject_cast<QMenu *>(widget); menu && menu->title().section(" · ", 0, 0).remove('&') == name) return menu;
                return nullptr;
            };
            const auto shows = [&](const QString &name, const QStringList &expected) {
                auto *opened = menu(name);
                if (!opened) { qCritical() << "FAIL no Mac menu" << name; return false; }
                auto commands = openedMenu(*opened);
                // Some titles end in a value, such as the speed.
                for (auto &command : commands) command.remove(QRegularExpression(" · [^\t]*"));
                if (commands == expected) return true;
                qCritical().noquote() << "FAIL the Mac" << name << "menu shows" << commands << "instead of" << expected;
                return false;
            };
            const QStringList file{"Open File…\t⌘O", "Open Subtitle File…\t⇧⌘O", "Find Subtitles Online…\t⇧⌘D", "Create Subtitles",
                "Save Screenshot\tC", "Export Clip", "Playback History\t⇧⌘H", "Close Window\t⌘W"};
            const QStringList clip{"Current Subtitle Line", "Last 10 Seconds", "Last 20 Seconds", "Last 60 Seconds", "Between Bookmarks"};
            const auto playback = [](const QString &toggle, const QString &loop, const QString &mute) {
                return QStringList{toggle + "\tSpace", "Back 10 Seconds\t←", "Forward 10 Seconds\t→", "Previous Frame\t,", "Next Frame\t.",
                    "Playback Speed", "Sleep Timer", "Previous File\tP", "Next File\tN", "Jump to Time, Chapters and Bookmarks…\t⌘J",
                    "Add Bookmark\tB", loop + "\tL", mute + "\tM", "Next Audio Track\tA", "Next Subtitle Track\tS"};
            };
            const auto view = [](const QString &floating) {
                return QStringList{"Aspect Ratio", "Episodes\t⌘E", "Visual Subtitle Sync\t⌘S", "Audio Sync", floating + "\t⌥⌘P", "Full Screen\tF"};
            };
            if (!shows("File", file) || !shows("Create Subtitles", {"For This Video…", "For Files…"}) || !shows("Export Clip", clip + QStringList{"Custom…\t⌥⌘E"}) ||
                !shows("Edit", {"Undo\t⌘Z", "Redo\t⇧⌘Z", "Cut\t⌘X", "Copy\t⌘C", "Paste\t⌘V", "Select All\t⌘A"}) ||
                !shows("Playback", playback(player.paused ? "Play" : "Pause", "Mark Loop Start", "Mute")) ||
                !shows("Playback Speed", {"Slower (−1×)\t⌥↓", "Faster (+1×)\t⌥↑", "Slower (−0.1×)\t⌥⇧↓", "Faster (+0.1×)\t⌥⇧↑", "Normal Speed (1.000×)\t⌥⌫"}) ||
                !shows("View", view("Picture in Picture")) || !shows("Help", {"What’s New in Player", "Keyboard Shortcuts\t⌘/"})) return false;
            qInfo("PASS every Mac menu command shows its shortcut");

            // Titles that change keep their keys.
            player.togglePause();
            player.toggleMute();
            player.abLoop.cycle();
            QMetaObject::invokeMethod(&root, "toggleClipEditor");
            if (!until("the clip editor opens for the Mac menus", [&] { return root.property("clipEditing").toBool() && player.volume() == 0; })) return false;
            if (!shows("Export Clip", clip + QStringList{"Close Clip Editor\t⌥⌘E"})) return false;
            QMetaObject::invokeMethod(&root, "toggleClipEditor");
            if (!until("the clip editor closes for the Mac menus", [&] { return !root.property("clipEditing").toBool(); })) return false;
            if (!shows("Playback", playback(player.paused ? "Play" : "Pause", player.abLoop.pending() ? "Mark Loop End" : "Mark Loop Start", "Unmute"))) return false;
            player.toggleMute();

            // A closed menu leaves every key to QML, except the one with a real shortcut.
            for (const char *name : {"File", "Create Subtitles", "Export Clip", "Edit", "Playback", "Playback Speed", "View", "Help"}) {
                const auto taken = keysTakenWhenClosed(*menu(name));
                if (taken == (QByteArray(name) == "File" ? QStringList{"Close Window"} : QStringList())) continue;
                qCritical() << "FAIL the closed Mac menu" << name << "takes the keys of" << taken;
                return false;
            }
            qInfo("PASS closed Mac menus leave the player's keys to QML");

            // An open menu runs its command once, and not behind a dialog.
            const bool episodes = root.property("showEpisodes").toBool();
            openedMenu(*menu("View"), "Episodes");
            if (!until("a shortcut pressed in an open Mac menu runs once", [&] { return root.property("showEpisodes").toBool() != episodes; })) return false;
            root.setProperty("showEpisodes", episodes);
            QMetaObject::invokeMethod(&root, "openShortcuts");
            if (!until("a dialog opens over the player for the Mac menus", [&] { return root.property("modalOpen").toBool(); })) return false;
            openedMenu(*menu("View"), "Episodes");
            processSmokeEvents();
            if (root.property("showEpisodes").toBool() != episodes) { qCritical("FAIL a Mac menu shortcut works behind a dialog"); return false; }
            qInfo("PASS a Mac menu shortcut stays off behind a dialog");
            QMetaObject::invokeMethod(root.findChild<QObject *>("shortcutsPopup"), "close");

            player.open(QFileInfo(originalFile).dir().filePath("Season 2/Audio only.m4a"));
            if (!until("audio for the Mac menus", [&] { return player.loaded && player.audioOnly(); })) return false;
            if (!shows("View", view("Mini Player"))) return false;
            qInfo("PASS Mac menu titles that change keep their shortcuts");

            // Without a video on screen only the files are left to choose, and behind a dialog nothing is.
            const auto creates = [&](bool video, bool files) {
                openedMenu(*menu("File"));
                auto *create = menu("Create Subtitles");
                const QList<bool> enabled{create->menuAction()->isEnabled(), create->actions()[0]->isEnabled(), create->actions()[1]->isEnabled()};
                if (enabled == QList<bool>{video || files, video, files}) return true;
                qCritical() << "FAIL the Mac Create Subtitles menu and its commands are enabled as" << enabled;
                return false;
            };
            if (!until("the dialog from before the audio closes", [&] { return !root.property("modalOpen").toBool(); })) return false;
            if (!creates(false, true)) return false;
            QMetaObject::invokeMethod(&root, "openShortcuts");
            if (!until("a dialog opens over the audio", [&] { return root.property("modalOpen").toBool(); })) return false;
            if (!creates(false, false)) return false;
            QMetaObject::invokeMethod(root.findChild<QObject *>("shortcutsPopup"), "close");
            if (!until("the dialog over the audio closes", [&] { return !root.property("modalOpen").toBool(); })) return false;
            player.open(originalFile);
            if (!until("video again after the Mac menus", [&] { return player.loaded && player.hasVideo && player.episode == 0 && !root.property("modalOpen").toBool(); })) return false;
            if (!creates(true, true)) return false;
            qInfo("PASS the Mac Create Subtitles menu offers what can be chosen");
        }
