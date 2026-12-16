        {
            // Headless runs never offer the notes, so stand in for a launch that follows an update.
            auto *news = root.findChild<QObject *>("whatsNew");
            auto *context = qmlContext(&root)->engine()->rootContext();
            auto *original = context->contextProperty("releaseNotes").value<QObject *>();
            if (!news || !original || original->property("pending").toBool()) return false;
            QByteArray text = "## 3.0.0 (2027-01-03)\n\nIntroduction.\n\n### Playback\n\n";
            for (int i = 0; i < 30; ++i) text += "- **Change** with `code` and a [link](https://example.org), long enough to wrap in a narrow window.\n";
            text += "\n## 2.0.0 (2027-01-02)\n\n- Earlier\n\n## 1.0.0 (2027-01-01)\n\n- First\n";
            const auto stored = [] { return QSettings().value("updates/lastVersion").toString(); };
            QSettings().setValue("updates/lastVersion", "1.0.0");
            ReleaseNotes updated(text, "3.0.0", false, true, false);
            // main.cpp owns the original. Put it back before this one goes away.
            struct Restore {
                QQmlContext *context; QObject *original;
                ~Restore() { context->setContextProperty("releaseNotes", original); }
            } restore{context, original};
            player.open(originalFile);
            context->setContextProperty("releaseNotes", &updated);
            QElapsedTimer settle;
            settle.start();
            if (!until("an update never interrupts the file that opened Player", [&] {
                return !news->property("visible").toBool() && player.loaded && player.position > .1 && settle.elapsed() > 900;
            })) return false;
            player.showHistory();
            const auto shown = [&] {
                return news->property("opened").toBool() && news->property("releases").toList().size() == 2;
            };
            if (!until("History shows the notes for each skipped version", shown) || stored() != "1.0.0") return false;
            player.open(originalFile);
            if (!until("a file opened over the notes closes them and plays", [&] {
                return !news->property("visible").toBool() && player.loaded && player.position > .1;
            }) || stored() != "1.0.0") return false;
            player.showHistory();
            if (!until("unread notes return with History", shown)) return false;
            auto *list = item("releaseList");
            auto *done = item("closeWhatsNew");
            if (!list || !done) return false;
            const auto before = window.size();
            const auto savedAppearance = qualityPrefs->property("appearance");
            for (int mode : {2, 1}) {
                qualityPrefs->setProperty("appearance", QVariantMap{{"mode", mode}, {"selected", mode == 2 ? 0 : 3}});
                if (mode == 1) window.resize(320, 200);
                if (!until(mode == 2 ? "release notes follow the dark theme" : "release notes fit the smallest light window", [&] {
                    auto *panel = news->property("background").value<QQuickItem *>();
                    return root.boundingRect().contains(panel->mapRectToScene(panel->boundingRect())) && list->height() > 20
                        && done->mapToScene({0, 0}).y() >= list->mapToScene({0, list->height()}).y()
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
            if (!keyPress(Qt::Key_Tab) || !until("Tab reaches Done", [&] { return done->hasActiveFocus(); })
                || !keyPress(Qt::Key_Space) || !until("Done marks the notes as read", [&] {
                return !news->property("visible").toBool() && stored() == "3.0.0" && !updated.pending();
            })) return false;
            // Escape works with the default too.
            hints->setTabFocusBehavior(Qt::TabFocusBehavior(Qt::TabFocusTextControls | Qt::TabFocusListControls));
            if (!QMetaObject::invokeMethod(&root, "openWhatsNew") || !until("Help reopens every version's notes", [&] {
                return news->property("opened").toBool() && news->property("releases").toList().size() == 3;
            })) return false;
            if (!keyPress(Qt::Key_Escape) || !until("Escape closes the notes", [&] {
                return !news->property("visible").toBool() && item("historyHome")->isVisible();
            })) return false;
            hints->setTabFocusBehavior(tabs);
        }
