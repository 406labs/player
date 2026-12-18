        {
            auto *filters = item("historyFilters");
            auto *cards = item("historyCards");
            auto *search = item("historySearch");
            if (!filters || !cards || !search) return false;
            const auto size = window.size();
            window.resize(1120, 740);
            const auto child = [&](int index, const char *name) {
                QQuickItem *card = nullptr;
                QMetaObject::invokeMethod(cards, "itemAt", Q_RETURN_ARG(QQuickItem *, card), Q_ARG(int, index));
                return card ? card->findChild<QQuickItem *>(name) : nullptr;
            };
            if (!until("mixed History keeps playback order and excludes audio from episode lists", [&] {
                const auto groups = history.groups();
                if (!filters->isVisible() || groups.size() != 4 || !groups.first().toMap()["available"].toBool()) return false;
                const auto track = groups.first().toMap(), video = groups.at(1).toMap();
                return track["audio"].toBool() && track["title"] == "Audio only" && track["next"].toString().isEmpty()
                    && !video["audio"].toBool() && video["folder"] == track["folder"]
                    && video["filenames"].toStringList() == QStringList{"Episode 1.mkv", "Intro.mkv"};
            })) return false;
            const auto mixedHistory = QSettings().value("history/recent").toByteArray();
            const auto sharedFolder = history.groups().first().toMap()["folder"];
            click(child(0, "historyRemoveCard"), .5);
            if (!until("removing audio keeps the video card in the same folder", [&] {
                const auto groups = History().groups();
                return groups.size() == 3 && !groups.first().toMap()["audio"].toBool()
                    && groups.first().toMap()["folder"] == sharedFolder
                    && item("historyUndo")->isVisible();
            })) return false;
            click(item("historyUndo"), .5);
            if (!until("Undo restores audio in the original mixed playback order", [&] {
                return cards->property("count") == 4 && QSettings().value("history/recent").toByteArray() == mixedHistory;
            })) return false;
            click(child(0, "seeFiles"), .5);
            if (!until("expanding audio leaves videos in the same folder collapsed", [&] {
                const auto groups = history.groups();
                const auto audio = groups.first().toMap();
                return !audio["loading"].toBool() && audio["expanded"].toBool() && audio["files"].toList().size() == 1
                    && !groups.at(1).toMap()["expanded"].toBool();
            })) return false;
            click(filters, .85);
            if (!until("audio groups by folder and shows the latest track’s artwork", [&] {
                auto *wave = child(0, "historyStill"), *cover = child(1, "historyStill");
                const auto music = history.groups().at(2).toMap();
                if (cards->property("count") != 2 || !wave || !cover || !wave->isVisible() || !cover->isVisible()
                    || music["history"].toList().size() != 2 || music["title"] != "Daybreak"
                    || child(1, "historyTitle")->property("text") != "Music") return false;
                const auto pixels = capture();
                const auto peak = pixels.pixelColor(wave->mapToScene(wave->boundingRect().center()).toPoint());
                const auto art = pixels.pixelColor(cover->mapToScene(cover->boundingRect().center()).toPoint());
                return peak.blue() > 160 && peak.green() > 160 && art.red() > 220 && art.blue() < 40;
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".history-audio.png");
            click(child(1, "seeFiles"), .5);
            if (!until("See Files shows separate posters for played and unplayed tracks", [&] {
                const auto music = history.groups().at(2).toMap();
                const auto rows = music["files"].toList();
                if (music["loading"].toBool() || rows.size() != 3 || rows.first().toMap()["title"] != "Prelude"
                    || rows.at(1).toMap()["title"] != "Daybreak" || rows.last().toMap()["recent"].toBool()) return false;
                auto *content = child(1, "historyFiles")->property("contentItem").value<QQuickItem *>();
                int posters = 0;
                for (auto *row : content->childItems()) {
                    auto *poster = row->findChild<QQuickItem *>("historyTrackPoster");
                    if (poster && poster->isVisible()) ++posters;
                }
                return posters == 3;
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".history-tracks.png");
            window.resize(320, 640);
            if (!until("narrow audio cards keep artwork, long folder paths and removal controls inside the window", [&] {
                auto *remove = child(0, "historyRemoveCard"), *wave = child(0, "historyStill");
                return remove && wave && wave->isVisible() && remove->isVisible()
                    && remove->mapToScene({remove->width(), 0}).x() < window.width();
            })) return false;
            window.resize(1120, 740);
            search->setProperty("text", "Prelude");
            if (!until("search finds an older track without changing the folder resume target", [&] {
                auto *list = child(0, "historyFiles");
                return cards->property("count") == 1 && list && list->property("count") == 1
                    && child(0, "historyTitle")->property("text") == "Music"
                    && history.groups().at(2).toMap()["title"] == "Daybreak";
            })) return false;
            search->setProperty("text", "West Daybreak");
            if (!until("group search matches artist and title", [&] {
                return cards->property("count") == 1 && child(0, "historyFiles")->property("count") == 1;
            })) return false;
            click(filters, .5);
            if (!until("Videos keeps the active search", [&] { return cards->property("count") == 0; })) return false;
            search->setProperty("text", "");
            if (!until("Videos only shows episode groups", [&] { return cards->property("count") == 2; })) return false;
            click(item("clearHistory"), .5);
            if (!until("clearing Videos asks for confirmation", [&] {
                return item("clearHistoryDialogCancel")->hasActiveFocus();
            })) return false;
            click(item("clearHistoryDialogAccept"), .5);
            if (!until("clearing Videos keeps both audio folders and their metadata after reload", [&] {
                const auto groups = History().groups();
                return !filters->isVisible() && groups.size() == 2 && groups.first().toMap()["audio"].toBool()
                    && groups.last().toMap()["history"].toList().size() == 2 && groups.last().toMap()["artist"] == "Elia West"
                    && cards->property("count") == 2;
            })) return false;
            history.removeFolder(history.groups().last().toMap()["folder"].toString(), true);
            if (!until("removing one audio folder leaves the other intact", [&] {
                const auto remaining = History().groups();
                return remaining.size() == 1 && remaining.first().toMap()["title"] == "Audio only";
            })) return false;
            window.resize(size);
        }
