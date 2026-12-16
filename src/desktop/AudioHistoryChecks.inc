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
                return track["audio"].toBool() && track["show"] == "Audio only" && track["next"].toString().isEmpty()
                    && !video["audio"].toBool() && video["folder"] == track["folder"]
                    && video["filenames"].toStringList() == QStringList{"Episode 1.mkv", "Intro.mkv"};
            })) return false;
            click(filters, .85);
            if (!until("Audio shows a waveform and the tagged cover with the saved track title", [&] {
                auto *wave = child(0, "historyStill"), *cover = child(1, "historyStill");
                if (cards->property("count") != 2 || !wave || !cover || !wave->isVisible() || !cover->isVisible()
                    || child(1, "historyTitle")->property("text") != "Daybreak") return false;
                const auto pixels = capture();
                const auto peak = pixels.pixelColor(wave->mapToScene(wave->boundingRect().center()).toPoint());
                const auto art = pixels.pixelColor(cover->mapToScene(cover->boundingRect().center()).toPoint());
                return peak.blue() > 160 && peak.green() > 160 && art.red() > 220 && art.blue() < 40;
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".history-audio.png");
            window.resize(320, 640);
            if (!until("narrow audio cards keep artwork, long folder paths and removal controls inside the window", [&] {
                auto *remove = child(0, "historyRemoveCard"), *wave = child(0, "historyStill");
                return remove && wave && wave->isVisible() && remove->isVisible()
                    && remove->mapToScene({remove->width(), 0}).x() < window.width();
            })) return false;
            window.resize(1120, 740);
            search->setProperty("text", "West Daybreak");
            if (!until("track search matches artist and title without duplicating the track", [&] {
                auto *title = child(0, "historyTitle");
                return cards->property("count") == 1 && title && title->property("text") == "Daybreak"
                    && !child(0, "historyFiles")->isVisible();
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
            if (!until("clearing Videos keeps both tracks and their metadata after reload", [&] {
                const auto groups = History().groups();
                return !filters->isVisible() && groups.size() == 2 && groups.first().toMap()["audio"].toBool()
                    && groups.last().toMap()["artist"] == "Elia West" && cards->property("count") == 2;
            })) return false;
            window.resize(size);
        }
