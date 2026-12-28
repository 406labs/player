        {
            // Closing the notes unloads them, so look them up each time.
            const auto news = [&] { return root.findChild<QObject *>("whatsNew"); };
            auto *context = qmlContext(&root)->engine()->rootContext();
            if (news()) { qCritical("FAIL the release notes are created before they open"); return false; }
            // Stand in for longer notes than any release has, keeping the shipped ones to put back.
            const auto shipped = context->contextProperty("releaseNotes");
            QByteArray text = "## 3.0.0 (2027-01-03)\n\nIntroduction.\n\n### Playback\n\n";
            for (int i = 0; i < 30; ++i) text += "- **Change** with `code` and a [link](https://example.org), long enough to wrap in a narrow window.\n";
            text += "\n## 2.0.0 (2027-01-02)\n\n- Earlier\n\n## 1.0.0 (2027-01-01)\n\n- First\n";
            context->setContextProperty("releaseNotes", ReleaseNote::rows(ReleaseNote::parse(text)));
            const auto shown = [&] {
                return news() && news()->property("opened").toBool() && news()->property("releases").toList().size() == 3;
            };
            if (!QMetaObject::invokeMethod(&root, "openWhatsNew") || !until("Help opens every version's notes", shown)) return false;
            player.open(originalFile);
            if (!until("a file opened over the notes closes them and plays", [&] {
                return !news() && player.loaded && player.position > .1;
            })) return false;
            player.showHistory();
            if (!until("History returns without the notes", [&] {
                return item("historyHome")->isVisible() && !news();
            })) return false;
            if (!QMetaObject::invokeMethod(&root, "openWhatsNew") || !until("Help opens the notes again", shown)) return false;
            auto *list = item("releaseList");
            auto *done = item("closeWhatsNew");
            if (!list || !done) return false;
            const auto before = window.size();
            const auto savedAppearance = qualityPrefs->property("appearance");
            for (int mode : {2, 1}) {
                qualityPrefs->setProperty("appearance", QVariantMap{{"mode", mode}, {"selected", mode == 2 ? 0 : 3}});
                if (mode == 1) window.resize(320, 200);
                if (!until(mode == 2 ? "release notes follow the dark theme" : "release notes fit the smallest light window", [&] {
                    auto *panel = news()->property("background").value<QQuickItem *>();
                    return root.boundingRect().contains(panel->mapRectToScene(panel->boundingRect())) && list->height() > 20
                        && done->isVisible() && done->mapToScene({0, done->height()}).y() <= list->mapToScene({0, 0}).y()
                        && panel->mapRectToScene(panel->boundingRect()).contains(done->mapRectToScene(done->boundingRect()))
                        && list->property("contentHeight").toReal() > list->height();
                })) return false;
                if (!output.isEmpty()) capture().save(output + (mode == 2 ? ".whats-new-dark.png" : ".whats-new-compact.png"));
            }
            window.resize(before);
            qualityPrefs->setProperty("appearance", savedAppearance);
            if (!until("notes take the keyboard", [&] { return list->hasActiveFocus(); })
                || !keyPress(Qt::Key_End) || !until("End scrolls to the oldest version", [&] {
                return list->property("atYEnd").toBool();
            })) return false;
            // By default macOS tabs only to text fields and lists. Check with its Keyboard navigation setting on.
            auto *hints = QGuiApplication::styleHints();
            const auto tabs = hints->tabFocusBehavior();
            hints->setTabFocusBehavior(Qt::TabFocusAllControls);
            if (!keyPress(Qt::Key_Home) || !keyPress(Qt::Key_Tab) || !keyPress(Qt::Key_Tab)
                || !until("Tab reaches each release link and scrolls it into view", [&] {
                auto *link = window.activeFocusItem();
                if (!link || link->objectName() != "releaseLink") return false;
                const auto top = link->mapToItem(list, {0, 0}).y();
                return list->property("contentY").toReal() > 0 && top >= 0 && top + link->height() <= list->height();
            })) return false;
            for (int step = 0; step < 12 && !done->hasActiveFocus(); ++step)
                if (!keyPress(Qt::Key_Tab)) return false;
            if (!until("Tab reaches the close button", [&] { return done->hasActiveFocus(); })
                || done->property("label").toString().isEmpty()
                || !keyPress(Qt::Key_Space) || !until("the close button closes the notes", [&] {
                return !news();
            })) return false;
            // Escape works with the default too.
            hints->setTabFocusBehavior(Qt::TabFocusBehavior(Qt::TabFocusTextControls | Qt::TabFocusListControls));
            if (!QMetaObject::invokeMethod(&root, "openWhatsNew") || !until("notes reopen", shown)
                || !keyPress(Qt::Key_Escape) || !until("Escape closes the notes", [&] {
                return !news() && item("historyHome")->isVisible();
            })) return false;
            hints->setTabFocusBehavior(tabs);
            context->setContextProperty("releaseNotes", shipped);
        }
