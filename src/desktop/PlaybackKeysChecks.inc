        {
            // Space and the arrows reach the player only while its own items have focus,
            // while window shortcuts such as M and F8 work from anywhere.
            const auto spaceToggles = [&](const char *name) {
                const bool before = player.paused;
                return keyPress(Qt::Key_Space) && until(name, [&] { return player.paused != before; });
            };
            const auto playing = [&](const char *name) {
                if (player.paused) player.togglePause();
                return until(name, [&] { return !player.paused; });
            };
            const auto folder = QFileInfo(originalFile).dir();
            // Keys sent to the video bubble up to the player, so either one has them.
            const auto playerHasKeys = [&] { return window.activeFocusItem() == video || window.activeFocusItem() == &root; };

            // Open with hands the file to the running window through the application.
            auto *app = static_cast<PlayerApplication *>(qApp);
            app->attach(player, window);
            app->open(QUrl::fromLocalFile(folder.filePath("Episode 10.mkv")));
            if (!until("a file handed to the open window takes the keys", [&] {
                return player.loaded && player.episode == 1 && playerHasKeys();
            }) || !spaceToggles("Space pauses the handed-over file") || !playing("handed-over file plays again")) return false;

            // When the player loses focus, the window itself keeps it and no key reaches the player,
            // while its shortcuts still work. This matches the report in which Space and the arrows stopped.
            root.setFocus(false);
            if (!until("focus left on the window returns to the video", [&] { return playerHasKeys(); }) ||
                !spaceToggles("Space works after focus returns") || !playing("playing after focus returns")) return false;
            item("historySearch")->forceActiveFocus();
            if (!until("the hidden history search never keeps focus", [&] { return !item("historySearch")->hasActiveFocus(); }) ||
                !spaceToggles("Space works after focusing the hidden search") || !playing("playing after the hidden search")) return false;

            const QPointF point = video->mapToScene({video->width() * .85, video->height() * .8});
            for (auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
                QMouseEvent event(type, point, point, window.mapToGlobal(point), Qt::RightButton,
                                  type == QEvent::MouseButtonPress ? Qt::RightButton : Qt::NoButton, Qt::NoModifier);
                QCoreApplication::sendEvent(&window, &event);
            }
            auto *menu = root.findChild<QObject *>("playbackMenu");
            if (!menu || !until("right click opens the playback menu for the focus check", [&] { return menu->property("opened").toBool(); }))
                return false;
            keyPress(Qt::Key_Escape);
            if (!until("closing the playback menu gives the keys back", [&] {
                return !menu->property("visible").toBool() && playerHasKeys();
            }) || !spaceToggles("Space works after the menu closes") || !playing("playing after the menu")) return false;

            click(item("volumeButton"), .5);
            if (!until("the volume popover keeps its own keys", [&] {
                return tools->property("opened").toBool() && window.activeFocusItem() && !playerHasKeys();
            })) return false;
            keyPress(Qt::Key_Escape);
            if (!until("Escape closes the volume popover and the keys return", [&] {
                return !tools->property("visible").toBool() && playerHasKeys();
            })) return false;

            // Switching to another window clears active focus. Coming back must find the field the user left.
            root.setProperty("showEpisodes", true);
            if (!until("episodes open for the window switch", [&] { return item("leftPanel") && item("leftPanel")->isEnabled(); })) return false;
            auto *search = item("episodeSearch");
            search->forceActiveFocus();
            QFocusEvent away(QEvent::FocusOut, Qt::ActiveWindowFocusReason);
            QCoreApplication::sendEvent(&window, &away);
            processSmokeEvents();
            QFocusEvent back(QEvent::FocusIn, Qt::ActiveWindowFocusReason);
            QCoreApplication::sendEvent(&window, &back);
            if (!until("switching windows leaves focus in the episode search", [&] { return search->hasActiveFocus(); })) return false;
            root.setProperty("showEpisodes", false);
            if (!until("episodes close after the window switch", [&] {
                return !item("leftPanel")->isVisible() && playerHasKeys();
            })) return false;

            // A press on the picture takes the keys back from a control that kept them.
            timeline->forceActiveFocus();
            click(video, .5);
            if (!until("a click on the picture gives the keys back", [&] { return playerHasKeys(); }) ||
                !spaceToggles("Space works after a click on the picture") || !playing("playing after the click")) return false;

            // A file that starts on its own leaves the user's typing alone.
            if (!QMetaObject::invokeMethod(&root, "openSettings")) return false;
            click(item("subtitleSettings"), .5);
            auto *font = item("subtitleFont");
            if (!until("Settings shows a text field", [&] { return font && font->isVisible(); })) return false;
            font->forceActiveFocus();
            player.open(originalFile);
            if (!until("a file starting behind Settings keeps the field's focus", [&] {
                return player.loaded && player.episode == 0 && font->hasActiveFocus();
            })) return false;
            click(item("closeSettings"), .5);
            if (!until("closing Settings gives the keys to the video", [&] {
                return !item("settingsWindow")->isVisible() && playerHasKeys();
            }) || !spaceToggles("Space works after Settings") || !playing("playing after Settings")) return false;
        }
