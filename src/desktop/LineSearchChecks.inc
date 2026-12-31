            // Looks for lines in the other episodes of a folder. smoke.sh makes them.
            auto *lines = qobject_cast<LineSearch *>(qmlContext(&root)->contextProperty("lineSearch").value<QObject *>());
            const QDir folder(QFileInfo(originalFile).dir());
            const auto first = folder.filePath("Lantern Quay S01E01 First Light.mkv"), third = folder.filePath("Lantern Quay S01E03.mkv");
            const auto text = [&](const char *name) { return item(name) ? item(name)->property("text").toString() : QString(); };
            const auto at = [&](const QString &file, double seconds) {
                return player.loaded && player.mediaPath() == file && std::abs(player.position - seconds) < 1;
            };
            // The names and lines in the list, as a screen reader says them.
            auto *list = item("episodeList");
            const auto row = [&](int index) {
                QQuickItem *entry = nullptr;
                QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, entry), Q_ARG(int, index));
                return entry ? entry->property("item").value<QQuickItem *>() : nullptr;
            };
            const auto spoken = [&](int index) {
                auto *about = row(index) ? QAccessible::queryAccessibleInterface(row(index)) : nullptr;
                return about ? about->text(QAccessible::Name) : QString();
            };
            // Leaves for History and presses the button of the card, which continues at this place.
            const auto continues = [&](const char *name, const QString &file, double place) {
                player.showHistory();
                QQuickItem *button = nullptr;
                if (!until(name, [&] {
                    button = visualChild(item("historyList"), "continueWatching");
                    return !player.loaded && item("historyHome")->isVisible() && button && button->isVisible() && button->isEnabled();
                })) return false;
                if (History().lastVideo()["path"] != file || std::abs(PlaybackStore().load(file).position - place) > .1) {
                    qCritical() << "FAIL History has the place" << History().lastVideo() << PlaybackStore().load(file).position << place;
                    return false;
                }
                click(button, .5);
                return until("Continue Watching leads there", [&] { return at(file, place) && !player.lookingUp(); });
            };
            player.seek(5);
            root.setProperty("showEpisodes", true);
            if (!lines || !until("the episode list offers to search the lines too", [&] {
                list = item("episodeList");
                return list && item("leftPanel")->opacity() == 1 && list->property("count") == 3 && list->property("currentIndex") == 1 &&
                       item("episodeSearch")->property("placeholderText") == "Search episodes and lines";
            })) return false;
            player.togglePause();
            if (!stopped("a place to come back to")) return false;
            const double place = player.position;
            auto *search = item("episodeSearch");
            const auto finds = [&](const char *words, const char *line) {
                root.setProperty("showEpisodes", true);
                search->setProperty("text", words);
                return until("the list finds the line", [&] {
                    return item("leftPanel")->opacity() == 1 && !lines->working() && list->property("count") == 1 && spoken(0).startsWith(line);
                });
            };
            search->forceActiveFocus();
            search->setProperty("text", "lighthouse key");
            if (!until("lines of all episodes are found, also those in two subtitles", [&] {
                return !lines->reading() && lines->summary() == "3 lines in 2 episodes" && list->property("count") == 3 &&
                       spoken(0) == "S01E01, 0:02, Who gave you the key to the lighthouse?" &&
                       spoken(1) == "S01E01, 0:07, The lighthouse was never locked, there is no key.";
            })) { qCritical() << lines->summary() << lines->unreadNote() << spoken(0) << spoken(1); return false; }
            if (text("lineSearchWordless") != "No text subtitles in S01E03" || !visualChild(list, "createForWordless") || lines->wordless() != QStringList{third}) {
                qCritical() << "FAIL the list says which episodes have no text" << lines->wordlessNote();
                return false;
            }
            qInfo("PASS the list says which episodes have no text");
            if (!output.isEmpty()) capture().save(output + ".lines.png");

            keyPress(Qt::Key_Return);
            if (!until("Return shows the first line and keeps the list", [&] {
                return at(first, 2.5) && !player.paused && player.lookingUp() && item("leftPanel")->isEnabled() && search->hasActiveFocus() &&
                       list->property("count") == 3 && !player.episodes.isEmpty();
            })) return false;
            auto *back = item("backToPlace");
            if (!until("the way back says where it leads", [&] { return back->isVisible() && item("lookBack")->opacity() == 1; }) ||
                back->property("text") != "Back to S01E02 · 0:05") { qCritical() << back->property("text"); return false; }
            if (!output.isEmpty()) capture().save(output + ".look-up.png");
            keyPress(Qt::Key_Down);
            keyPress(Qt::Key_Down);
            if (!until("Down goes through the lines", [&] { return row(1) && row(1)->hasActiveFocus(); })) return false;
            keyPress(Qt::Key_Up);
            keyPress(Qt::Key_Up);
            if (!until("Up returns to the search", [&] { return search->hasActiveFocus(); })) return false;
            keyPress(Qt::Key_Down);
            keyPress(Qt::Key_Down);
            keyPress(Qt::Key_Return);
            if (!until("another line of the same episode is shown", [&] { return at(first, 7.5); })) return false;
            if (back->property("text") != "Back to S01E02 · 0:05" || PlaybackStore().load(first).duration > 0 ||
                history.lastVideo()["path"] != originalFile || history.videos().size() != 1) {
                qCritical() << "FAIL looking something up leaves History and the saved place alone" << history.videos();
                return false;
            }
            qInfo("PASS looking something up leaves History and the saved place alone");
            // Quitting now saves no more than this, and the next start continues from what is saved.
            player.settledPosition();
            player.save();
            if (History().lastVideo()["path"] != originalFile || std::abs(PlaybackStore().load(originalFile).position - place) > .1 ||
                PlaybackStore().load(first).duration > 0) {
                qCritical() << "FAIL quitting during a look-up keeps the old place" << PlaybackStore().load(originalFile).position << place;
                return false;
            }
            qInfo("PASS quitting during a look-up keeps the old place");
            const auto policy = player.videoPolicy();
            player.setVideoPolicy("always");
            player.seek(player.duration - .3);
            if (!until("the episode ends during the look-up", [&] { return player.paused && player.position > player.duration - .1; }) ||
                !scansDone("nothing else opens after it") || player.mediaPath() != first || !player.nextFile.isEmpty() || !player.lookingUp()) return false;
            player.setVideoPolicy(policy);
            click(back, .5);
            if (!until("the way back leads to the old place and keeps the list", [&] {
                return at(originalFile, place) && !player.lookingUp() && !item("lookBack")->isVisible() && item("leftPanel")->isEnabled() &&
                       search->property("text") == "lighthouse key" && list->property("count") == 3;
            })) return false;
            if (PlaybackStore().load(first).duration > 0) { qCritical("FAIL the other episode keeps its place"); return false; }
            player.seek(place);
            player.togglePause();
            if (!stopped("the same place again")) return false;
            click(row(1), .5);
            if (!until("a click shows a line too", [&] { return at(first, 7.5) && player.lookingUp(); }) ||
                !continues("leaving without going back keeps the old place", originalFile, place)) return false;
            if (PlaybackStore().load(first).duration > 0 || history.videos().size() != 1) { qCritical("FAIL the episode of the line stays out of History"); return false; }

            // In the same episode, and staying there.
            player.seek(3);
            player.togglePause();
            if (!stopped("another place to come back to")) return false;
            const double other = player.position;
            const auto here = QString("Back to 0:%1").arg(int(other), 2, 10, QChar('0'));
            if (!finds("whole harbour", "S01E02, 0:09")) return false;
            click(row(0), .5);
            if (!until("a line of the open episode is shown", [&] { return at(originalFile, 9.5) && player.lookingUp(); }) ||
                !continues("leaving the same episode keeps its old place", originalFile, other)) return false;
            player.seek(other);
            player.togglePause();
            if (!stopped("the other place again") || !finds("whole harbour", "S01E02, 0:09")) return false;
            click(row(0), .5);
            // This close to the end, a place only counts once something has played there.
            if (!until("it's shown without opening the file again", [&] {
                return at(originalFile, 9.5) && player.position > 9.6 && back->property("text") == here && item("lookBack")->opacity() == 1;
            })) {
                qCritical() << player.position << back->property("text") << here;
                return false;
            }
            click(item("stayHere"), .5);
            if (!until("staying here removes the way back", [&] { return !player.lookingUp() && !item("lookBack")->isVisible(); })) return false;
            if (std::abs(PlaybackStore().load(originalFile).position - player.position) > 1) {
                qCritical() << "FAIL staying here saves the place" << PlaybackStore().load(originalFile).position << player.position;
                return false;
            }
            player.togglePause();
            if (!finds("who gave you", "S01E01, 0:02")) return false;
            if (player.enoughToStay != 120) { qCritical("FAIL it takes two minutes to keep watching there"); return false; }
            player.enoughToStay = 1.5;
            double stayed = -1;
            bool early = false;
            const auto staying = QObject::connect(&player, &Playback::lookUpChanged, &player, [&] { if (!player.lookingUp()) stayed = player.position; });
            click(row(0), .5);
            if (!until("whoever plays on keeps watching there", [&] {
                early |= player.lookingUp() && (history.lastVideo()["path"] != originalFile || PlaybackStore().load(first).duration > 0);
                return player.mediaPath() == first && !player.lookingUp() && history.lastVideo()["path"] == first && PlaybackStore().load(first).position > 3.9;
            })) return false;
            QObject::disconnect(staying);
            player.enoughToStay = 120;
            if (early || stayed < 3.9) { qCritical() << "FAIL the old place stays until then" << early << stayed; return false; }
            player.togglePause();
            if (!stopped("the new place") || !continues("after that, History has the new place", first, player.position)) return false;
            player.togglePause();
            if (!finds("who gave you", "S01E01, 0:02")) return false;
            // The time in the list is the one at which mpv shows the line.
            double start = -1;
            const double said = lines->data(lines->index(0), LineSearch::Time).toDouble();
            player.chooseTrack(false, player.subtitleTracks.first().toMap()["trackId"].toInt());
            player.seek(said + .2);
            if (!until("a line starts exactly when the list says", [&] {
                return mpv_get_property(player.handle(), "sub-start", MPV_FORMAT_DOUBLE, &start) >= 0 && std::abs(start - said) < .01;
            })) { qCritical() << start << said << player.position; return false; }
            search->setProperty("text", "submarine");
            if (!until("a search without a match says so", [&] { return lines->summary() == "No lines found" && list->property("count") == 0 && text("episodeListEmpty") == "No lines found"; })) return false;

            // Episodes are found by name as before, and before the lines.
            search->setProperty("text", "slack water");
            if (!until("episodes are found by name", [&] {
                return list->property("count") == 2 && spoken(0).startsWith("Lantern Quay S01E02 Slack Water") && spoken(1).startsWith("S01E01, 0:0");
            })) { qCritical() << list->property("count") << spoken(0) << spoken(1); return false; }
            click(visualChild(list, "createForWordless"), .5);
            if (!until("subtitles can be created for the episodes without text", [&] { return pageShown("createPanel"); })) return false;
            if (!QMetaObject::invokeMethod(root.findChild<QObject *>("createPanel"), "close") ||
                !until("the form closes", [&] { return !pageShown("createPanel"); })) return false;

            // The text belongs to History.
            const QDir saved(QFileInfo(HistoryStills::folder()).path() + "/episode-lines");
            if (saved.entryList(QDir::Files).size() != 3) { qCritical() << "FAIL the text is kept for the next start" << saved.entryList(QDir::Files); return false; }
            history.clear();
            if (!saved.entryList(QDir::Files).isEmpty()) { qCritical("FAIL clearing History deletes the text"); return false; }
            qInfo("PASS clearing History deletes the text");
