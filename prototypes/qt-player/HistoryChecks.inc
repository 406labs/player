        {
            click(item("episodesButton"), .5);
            if (!until("current episode selected", [&] {
                return item("episodeList")->isVisible() && item("episodeList")->property("currentIndex") == 1;
            })) return false;
            item("episodeSearch")->setProperty("text", "10 épiso");
            if (!until("episode search keeps source index", [&] {
                return item("episodeList")->property("count") == 1 && item("episodeList")->property("currentIndex") == 0;
            })) return false;
            click(item("currentEpisode"), .5);
            if (!until("jump to current clears episode search", [&] {
                return item("episodeList")->property("count") == 2 && item("episodeList")->property("currentIndex") == 1;
            })) return false;
            click(item("episodesHistory"), .5);
            if (!until("history groups both plays by folder", [&] {
                const auto groups = history.groups();
                return item("historyHome")->isVisible() && groups.size() == 1 &&
                    groups.first().toMap()["history"].toList().size() == 2 &&
                    groups.first().toMap()["available"].toBool();
            })) return false;
            auto *searchHistory = item("historySearch");
            searchHistory->setProperty("text", "not-present");
            if (!until("empty history search", [&] { return item("historyList")->property("count") == 0; })) return false;
            searchHistory->setProperty("text", "2 épiso");
            if (!until("history search keeps latest episode as continue target", [&] {
                return item("historyList")->property("count") == 1 && history.groups().first().toMap()["name"] == "Episode 10.mkv";
            })) return false;
            searchHistory->setProperty("text", "");
            const auto latest = history.groups().first().toMap();
            const auto dir = latest["folder"].toString();
            const auto path = latest["path"].toString();
            history.removeFile(path);
            history.expand(dir, true);
            if (!until("See Files includes media outside history in natural order", [&] {
                const auto group = history.groups().first().toMap();
                const auto files = group["files"].toList();
                return !group["loading"].toBool() && files.size() == 2 && group["next"] == path &&
                    !files.last().toMap()["recent"].toBool() && files.first().toMap()["percent"].toInt() > 0;
            })) return false;
            if (!until("local history still renders upright", [&] {
                auto *entry = item("historyList")->property("currentItem").value<QQuickItem *>();
                auto *image = entry ? entry->findChild<QQuickItem *>("historyStill") : nullptr;
                if (!image || !image->isVisible()) return false;
                const QImage pixels = capture();
                const auto top = pixels.pixelColor(image->mapToScene({image->width()/2, image->height()/4}).toPoint());
                const auto bottom = pixels.pixelColor(image->mapToScene({image->width()/2, image->height()*.75}).toPoint());
                return top.red() > top.blue() + 80 && bottom.blue() > bottom.red() + 80;
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".history.png");
            const auto first = history.groups().first().toMap()["path"].toString();
            history.removeFolder(dir);
            if (!until("history removal keeps files and progress", [&] {
                return History().groups().isEmpty() && QFileInfo::exists(path) && PlaybackStore().load(first).percent() > 0;
            })) return false;
        }
