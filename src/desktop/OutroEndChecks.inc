        {
            // An outro that goes on until the end of the file. Skipping it finishes the episode, as playing it to the end would.
            const QDir folder(QFileInfo(originalFile).dir().filePath("Outros"));
            auto *segments = qobject_cast<Segments *>(qmlContext(&root)->contextProperty("segments").value<QObject *>());
            const auto watched = [&](const QString &name) { return PlaybackStore().load(folder.filePath(name)).watched(); };
            int opened = 0;
            QObject opening;
            QObject::connect(&player, &Playback::mediaReady, &opening, [&] { ++opened; });
            // The button takes a moment to click. Anything after that belongs to the outro that is skipped.
            bool heard = false;
            QObject::connect(&player, &Playback::changed, &opening, [&] { heard = heard || (player.position > 25 && player.position < 31); });
            const auto play = [&](const QString &name) {
                opened = 0;
                player.openAt(folder.filePath(name), 17);
                return until("an episode plays before its outro", [&] {
                    return player.loaded && player.title == name && !player.paused && player.position > 17 && player.position < 20;
                });
            };
            if (!play("1.mkv")) return false;
            for (const char *name : {"1.mkv", "2.mkv", "3.mkv"})
                segments->assume(folder.filePath(name), {{{20, player.duration}, EpisodeAudio::Kind::Outro}});
            player.setVideoPolicy("always");
            segments->setProperty("autoOutro", true);
            const auto next = [&] {
                return player.loaded && !player.paused && player.title == "2.mkv" && player.nextFile.isEmpty() &&
                    !prompt->property("visible").toBool() && watched("1.mkv") && !watched("2.mkv") && opened == 2;
            };
            if (!until("skipping an outro at the end of the file starts the next episode", [&] { return next() && player.position > .1 && player.position < 5; }) ||
                !scansDone("folder scans finish after the skip") ||
                !until("the next episode starts only once", [&] { return player.position > 2 && player.position < 17; })) return false;
            if (!next() || heard) {
                qCritical() << "FAIL the episode after a skipped outro goes on" << player.title << player.position << opened << heard << watched("1.mkv") << watched("2.mkv");
                return false;
            }

            segments->setProperty("autoOutro", false);
            player.setVideoPolicy("never");
            if (!play("2.mkv") || !until("the outro at the end of the file has a button", [&] {
                return player.position > 20 && segments->active() == 2 && item("skipSegment")->isVisible();
            })) return false;
            click(item("skipSegment"), .5);
            // An earlier check can leave the pointer on the timeline, where the preview covers a part of the picture.
            pointer(video, .5, QEvent::MouseMove);
            const auto stays = [&] {
                return player.loaded && player.paused && player.title == "2.mkv" && player.position == player.duration && watched("2.mkv") &&
                    player.nextFile.isEmpty() && !prompt->property("visible").toBool() && !item("historyHome")->isVisible() &&
                    opened == 1 && !heard && orientedVideo();
            };
            if (!until("the last picture stays after a skip to the end of the file", stays) ||
                !scansDone("folder scans finish after the last picture") || !stays()) {
                const QImage im = capture();
                const int middle = im.width() / 2, height = int(video->height());
                qCritical() << "FAIL nothing follows a skip to the end of the file" << player.title << player.position << player.paused
                            << watched("2.mkv") << player.nextFile << prompt->property("visible").toBool() << item("historyHome")->isVisible()
                            << opened << heard << im.size() << video->mapRectToScene(video->boundingRect())
                            << im.pixelColor(middle, height / 4) << im.pixelColor(middle, height * 3 / 4);
                return false;
            }
            for (const char *name : {"1.mkv", "2.mkv", "3.mkv"}) segments->assume(folder.filePath(name), {});
            player.setVideoPolicy("ask");
        }
