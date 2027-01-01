            // A folder in which episode 2 is a link to a file in another folder, 4 is a link to 3, and a second way into that
            // folder. smoke.sh makes them, and watches what the window's thread asks about them. So only names are used here.
            const QString drive = qEnvironmentVariable("PLAYER_QT_LINKS_TEST"), show = drive + "/Show/", elsewhere = drive + "/Store/Other 7.mkv";
            const QStringList names{"Lanterns 1.mkv", "Lanterns 2.mkv", "Lanterns 3.mkv", "Lanterns 4.mkv", "Lanterns 5.mkv"};
            const auto episode = [&](int number) { return show + names[number - 1]; };
            const auto realFile = [&](int number) { return number == 2 ? elsewhere : episode(number == 4 ? 3 : number); };
            // It plays, and is the current one in the list of its folder.
            const auto playing = [&](int number) {
                return player.loaded && !player.paused && player.position > 0 && player.path() == realFile(number) && player.title == names[number - 1] &&
                    player.episodes == names && player.episode == number - 1;
            };
            const auto opens = [&](int number, double seconds = -1) {
                player.openAt(episode(number), seconds);
                return until(qPrintable(QString("episode %1 opens in its folder").arg(number)), [&] { return playing(number); });
            };
            const auto steps = [&](const char *name, int direction, int number) {
                player.stepEpisode(direction);
                return until(name, [&] { return playing(number); }) && scansDone("nothing else opens");
            };
            const auto savedPlace = [](const QString &file) {
                double place = -1;
                std::thread([&] { place = PlaybackStore().load(file).position; }).join();
                return place;
            };
            auto *prefs = qmlContext(&root)->contextProperty("prefs").value<QObject *>();
            auto *lines = qobject_cast<LineSearch *>(qmlContext(&root)->contextProperty("lineSearch").value<QObject *>());
            if (!prefs || !lines) return false;
            // The list reads how far the episodes were watched while it's shown, and another file closes it.
            const auto record = [&](int number) { return player.history.records()[names[number - 1]].toMap(); };
            const auto listShown = [&] { root.setProperty("showEpisodes", true); };
            const auto row = [&](int number) {
                QQuickItem *entry = nullptr;
                if (auto *list = item("episodeList")) QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, entry), Q_ARG(int, number - 1));
                return entry ? entry->property("item").value<QQuickItem *>() : nullptr;
            };
            const auto choosesInPanel = [&](const QString &start) {
                player.open(start);
                root.setProperty("showEpisodes", false);
                if (!until("the first episode plays", [&] { return playing(1); })) return false;
                root.setProperty("showEpisodes", true);
                for (int number : {2, 4, 3, 2, 5}) {
                    if (!until("Episodes lists them", [&] { return item("leftPanel") && item("leftPanel")->x() == 0 && row(number) && !row(number)->property("highlighted").toBool(); }))
                        return false;
                    click(row(number), .5);
                    if (!until(qPrintable(QString("episode %1 plays once it's chosen in the panel, which stays open").arg(number)), [&] {
                        return playing(number) && root.property("showEpisodes").toBool() && row(number) && row(number)->property("highlighted").toBool();
                    }) || !scansDone("nothing else opens") || !playing(number)) return false;
                }
                return true;
            };
            player.setVideoPolicy("never");
            const QList<QPair<const char *, std::function<bool()>>> parts{
                {"the panel", [&] { return choosesInPanel(episode(1)); }},
                {"the panel in a linked folder", [&] { return choosesInPanel(drive + "/Way/" + names[0]); }},
                {"Next and Previous", [&] {
                    return opens(1) && steps("Next opens a linked episode", 1, 2) && steps("Next goes on from it in the same folder", 1, 3) &&
                        steps("Next leaves out the same episode under another name", 1, 5) && steps("Previous leaves it out too", -1, 3) &&
                        steps("Previous opens a linked episode", -1, 2) && steps("Previous goes on from it", -1, 1) &&
                        opens(4) && steps("Next goes on from a link to its neighbor", 1, 5) && opens(4) && steps("so does Previous", -1, 2);
                }},
                {"autoplay", [&] {
                    player.setVideoPolicy("always");
                    const auto back = qScopeGuard([&] { player.setVideoPolicy("never"); });
                    return opens(2, 11) && until("the next episode follows a linked one", [&] { return playing(3); }) &&
                        opens(3, 11) && until("no episode follows itself", [&] { return playing(5); });
                }},
                {"progress", [&] {
                    for (int number : {2, 4}) {
                        if (!opens(number, 4) || !opens(1)) return false;
                        listShown();
                        if (!until("the list shows how far a linked episode was watched", [&] { return record(number)["percent"].toInt() >= 30 && !record(number)["watched"].toBool(); }))
                            return false;
                        if (number == 4 && record(3) != record(4)) { qCritical() << "FAIL a link and its file have the same progress" << record(3) << record(4); return false; }
                        if (savedPlace(realFile(number)) < 4) { qCritical() << "FAIL the file has the place" << savedPlace(realFile(number)); return false; }
                    }
                    if (!opens(4, 11) || !opens(1)) return false;
                    listShown();
                    return until("a link and its file are marked as watched", [&] { return record(3)["watched"].toBool() && record(4)["watched"].toBool(); });
                }},
                {"the question at the end", [&] {
                    player.setVideoPolicy("ask");
                    const auto back = qScopeGuard([&] { player.setVideoPolicy("never"); });
                    for (int number : {2, 3, 4}) {
                        const int next = number == 2 ? 3 : 5;
                        if (!opens(number, 11) || !until("the next episode is offered", [&] { return player.nextFile == names[next - 1]; })) return false;
                        player.respondToNext(true, false);
                        if (!until("and plays", [&] { return playing(next); })) return false;
                    }
                    return true;
                }},
                {"Continue Watching and the Play key", [&] {
                    prefs->setProperty("keyContinues", true);
                    const auto back = qScopeGuard([&] { prefs->setProperty("keyContinues", false); });
                    // Leaves a single card, with the button to press.
                    player.showHistory();
                    player.history.clear();
                    if (!opens(3, 11)) return false;
                    player.showHistory();
                    QQuickItem *button = nullptr;
                    if (!until("after an episode they go on with the one that Next opens", [&] {
                        button = visualChild(item("historyList"), "continueWatching");
                        return player.continuation == episode(5) && button && button->isVisible() && button->isEnabled();
                    })) { qCritical() << player.continuation; return false; }
                    click(button, .5);
                    return until("Continue Watching opens it", [&] { return playing(5); });
                }},
                {"a linked folder", [&] {
                    const auto through = [&](int number, double seconds) {
                        player.openAt(drive + "/Way/" + names[number - 1], seconds);
                        return until("an episode opens through a linked folder", [&] { return playing(number); });
                    };
                    player.showHistory();
                    player.history.clear();
                    if (!through(1, 4) || !through(3, 11) || !through(5, -1)) return false;
                    listShown();
                    if (!until("the list has their progress", [&] { return record(1)["percent"].toInt() >= 30 && record(3)["watched"].toBool(); })) return false;
                    const auto marks = player.history.records();
                    const auto files = player.history.videos();
                    if (files != QStringList{episode(5), episode(3), episode(1)}) { qCritical() << "FAIL History has the real folder" << files; return false; }
                    if (!opens(1)) return false;
                    if (player.position < 4) { qCritical() << "FAIL the same file goes on where it was" << player.position; return false; }
                    if (!opens(5)) return false;
                    listShown();
                    if (!until("the real folder has the same progress", [&] { return record(1)["percent"].toInt() >= 30; })) return false;
                    if (player.history.records()[names[2]] != marks[names[2]] || record(4) != record(3)) { qCritical() << "FAIL both ways have the same marks" << marks << player.history.records(); return false; }
                    if (player.history.videos() != QStringList{episode(5), episode(1), episode(3)}) { qCritical() << "FAIL History has each once" << player.history.videos(); return false; }
                    return true;
                }},
                {"subtitles", [&] {
                    if (!opens(2)) return false;
                    const auto outside = [&] {
                        QStringList files;
                        for (const auto &track : player.subtitleTracks) files << QDir::fromNativeSeparators(track.toMap()["external"].toString());
                        return files;
                    };
                    if (!until("the subtitles next to the file are there", [&] { return outside().contains(drive + "/Store/Other 7.srt"); })) return false;
                    listShown();
                    item("episodeSearch")->setProperty("text", "closing line");
                    const bool found = until("the search finds a line in them", [&] { return lines->rowCount() > 0 && row(1) && row(1)->property("timestamp").toString() == "0:07"; });
                    item("episodeSearch")->setProperty("text", "");
                    return found;
                }},
                {"History", [&] {
                    player.showHistory();
                    player.history.clear();
                    // As an earlier version saved it: by the real file.
                    player.openAt(elsewhere, 6);
                    if (!until("the file behind the link opens in its own folder", [&] { return player.loaded && player.path() == elsewhere && player.position > 6 && player.episodes.size() == 3 && player.episode == 1; }))
                        return false;
                    if (!opens(1) || !opens(2)) return false;
                    if (player.position < 6) { qCritical() << "FAIL the link goes on where the file was" << player.position; return false; }
                    if (player.history.videos() != QStringList{elsewhere, episode(1)}) { qCritical() << "FAIL History has each episode once" << player.history.videos(); return false; }
                    return true;
                }},
                {"looking something up", [&] {
                    if (!opens(2, 4)) return false;
                    int openings = 0;
                    QObject watcher;
                    QObject::connect(&player, &Playback::mediaChanging, &watcher, [&] { ++openings; });
                    player.lookUp(episode(2), 8);
                    if (!until("a line in the open episode only jumps there", [&] { return playing(2) && player.position >= 8 && player.lookingUp() && player.lookedFrom()["here"].toBool(); })) return false;
                    if (openings) { qCritical("FAIL the open episode opens again"); return false; }
                    player.goBack();
                    if (!until("and back", [&] { return playing(2) && player.position < 7 && !player.lookingUp(); })) return false;
                    root.setProperty("showEpisodes", true);
                    player.lookUp(episode(1), 3);
                    root.setProperty("showEpisodes", true);
                    if (!until("a line in another episode", [&] { return playing(1) && player.lookingUp() && player.lookedFrom()["file"] == names[1]; })) return false;
                    root.setProperty("showEpisodes", true);
                    player.goBack();
                    return until("the way back leads to the linked episode in its folder", [&] { return playing(2) && !player.lookingUp() && root.property("showEpisodes").toBool(); });
                }},
            };
            QStringList wrong;
            for (const auto &[name, right] : parts) if (!right()) wrong << name;
            if (!wrong.isEmpty()) { qCritical().noquote() << "FAIL linked episodes:" << wrong.join(", "); return false; }
