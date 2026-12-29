        {
            // mpv reports the usual end when the rest of a file is missing. Player keeps the place, and nothing follows.
            const QDir folder(QFileInfo(originalFile).dir().filePath("Early"));
            auto *prefs = qmlContext(&root)->contextProperty("prefs").value<QObject *>();
            const auto saved = [&](const QString &name) { return PlaybackStore().load(folder.filePath(name)); };
            const auto play = [&](const QString &name, double from) {
                player.openAt(folder.filePath(name), from);
                return until("a file that may end early plays", [&] {
                    return player.loaded && player.title == QFileInfo(name).fileName() && player.position >= from;
                });
            };
            // Stopped in this part of the file, saved there, and still open once every folder scan has finished.
            // mpv can report the end while the last sound is still on its way out. The shown time then goes on a little.
            const auto keeps = [&](const char *name, const QString &file, double from, double to) {
                const auto kept = [&] {
                    const auto record = saved(file);
                    return player.loaded && player.title == QFileInfo(file).fileName() && player.paused &&
                        player.position > from && player.position < to && record.position > from && std::abs(record.position - player.position) < 1 &&
                        !record.watched() && record.resumePosition() == record.position && player.nextFile.isEmpty() &&
                        !prompt->property("visible").toBool();
                };
                if (until(name, kept) && scansDone("folder scans finish after an early end") && kept()) return true;
                const auto record = saved(file);
                qCritical() << "FAIL" << name << player.title << player.position << "of" << player.duration << "paused" << player.paused
                            << "saved" << record.position << record.percent() << "%, next" << player.nextFile;
                return false;
            };
            // The next file would start by itself.
            player.setVideoPolicy("always");
            player.setAudioPolicy("always");
            prefs->setProperty("crossfade", 0);

            // Whole, though its subtitles make it look 3 s longer.
            if (!play("1 Subtitle.mkv", 10.5) || player.duration < 14.9 ||
                !until("a video whose subtitles last longer still finishes", [&] {
                    return player.loaded && player.title == "2 Cut.mkv" && saved("1 Subtitle.mkv").watched();
                })) return false;

            for (const QString name : {"2 Cut.mkv", "3 Cut.mp4", "4 Zeros.mkv"}) {
                if (!play(name, 11.5) || !keeps("a video that ends early keeps its place", name, 13, 14.5)) return false;
                const double place = player.position;
                player.showHistory();
                if (!until("History shows where the video ended", [&] {
                    const auto recent = history.groups().value(0).toMap();
                    return recent["path"] == QFileInfo(folder.filePath(name)).canonicalFilePath() && !recent["watched"].toBool() &&
                        std::abs(recent["position"].toDouble() - place) < .01;
                })) return false;
                player.open(folder.filePath(name));
                if (!keeps("a video that ended early opens at the same place", name, 13, 14.5)) return false;
                // MP4 has its index at the start, so mpv finds no picture there and reports the stated length.
                player.seek(25);
                if (!keeps("a jump past the data of a video doesn't finish it", name, 13, 25.1)) return false;
            }
            if (!play("2 Cut.mkv", 11.5) || !keeps("a video ends early once more", "2 Cut.mkv", 13, 14.5)) return false;
            player.togglePause();
            if (!until("play starts a video that ended early over", [&] { return !player.paused && player.position > .1 && player.position < 3; }))
                return false;

            // The time spent paused where the data ends doesn't count as played. mpv has no new time to report there.
            player.seek(11.5);
            if (!keeps("a video ends early after a jump too", "2 Cut.mkv", 13, 14.5)) return false;
            player.setSpeed(4);
            player.seek(25);
            QElapsedTimer paused;
            paused.start();
            if (!until("a video stays paused where its data ends", [&] { return paused.elapsed() > 4500; })) return false;
            player.togglePause();
            if (!until("play has nothing left to show", [&] {
                int eof = 0;
                return mpv_get_property(player.handle(), "eof-reached", MPV_FORMAT_FLAG, &eof) >= 0 && eof;
            }) || !keeps("a pause where the data ends doesn't finish the video", "2 Cut.mkv", 13, 14.5)) return false;
            player.setSpeed(1);

            // A sleep timer stops at the last file it lets play, and an earlier one that ends early counts nothing.
            if (!play("2 Cut.mkv", 11.5)) return false;
            player.sleep.choose(SleepTimer::Episodes2);
            if (!keeps("a sleep timer doesn't load what follows an early end", "2 Cut.mkv", 13, 14.5)) return false;
            if (player.sleep.remaining() != "2 left") { qCritical() << "FAIL a video that ends early counts for the sleep timer" << player.sleep.remaining(); return false; }
            player.sleep.clear();
            if (!play("2 Cut.mkv", 11.5)) return false;
            player.sleep.choose(SleepTimer::Episodes1);
            if (!until("a sleep timer stops where its last file ends early", [&] {
                const auto record = saved("2 Cut.mkv");
                return !player.loaded && !player.sleep.active() && item("historyHome")->isVisible() && !record.watched() &&
                    record.position > 13 && record.position < 14.5;
            })) return false;

            // A real end still finishes the file, and play starts it over.
            player.setVideoPolicy("never");
            if (!play("5 Whole.mkv", 33) || !until("a whole video finishes", [&] {
                return player.paused && player.position == player.duration && saved("5 Whole.mkv").watched();
            })) return false;
            player.togglePause();
            if (!until("a finished video repeats", [&] { return !player.paused && player.position > .1 && player.position < 3; })) return false;

            // The last picture of this one stays for 20 s, so mpv's time stops 20 s before the end. At 4x that takes 5 s.
            for (const double from : {3., 10.}) {
                player.setSpeed(4);
                if (!play("6 Still.mp4", from)) return false;
                // It stays as long as the speed said when it appeared, whatever the speed is later.
                if (from == 3) {
                    QElapsedTimer standing;
                    if (!until("the last picture stays on screen", [&] {
                        if (player.position > 3.95 && !standing.isValid()) standing.start();
                        return standing.isValid() && standing.elapsed() > 500 && !player.paused;
                    })) return false;
                    player.setSpeed(1);
                }
                if (!until("a silent video that ends on a still picture finishes", [&] {
                    return player.paused && player.position == player.duration && player.duration > 23 && saved("6 Still.mp4").watched();
                })) return false;
                player.setSpeed(1);
            }

            // An estimated length says nothing about an early end. This one stays too long.
            if (!play("Songs/1 Estimate.mp3", 0)) return false;
            if (player.duration < 20) { qCritical() << "FAIL the song's estimate is too long" << player.duration; return false; }
            player.setSpeed(4);
            if (!until("a song with too long an estimate still finishes", [&] {
                return player.loaded && player.title == "2 Cut.flac" && saved("Songs/1 Estimate.mp3").watched();
            })) return false;
            player.setSpeed(1);
            prefs->setProperty("crossfade", 4);
            if (!play("Songs/2 Cut.flac", 5) || !keeps("a song that ends early blends into nothing", "Songs/2 Cut.flac", 6, 9)) return false;
            if (player.audibleHandles().size() != 1) { qCritical("FAIL no other track is heard after an early end"); return false; }
            player.seek(13);
            if (!keeps("a jump past the data of a song doesn't finish it", "Songs/2 Cut.flac", 6, 13.1)) return false;
            if (!play("Songs/2 Cut.flac", 5) || !keeps("a song ends early once more", "Songs/2 Cut.flac", 6, 9)) return false;
            const double place = player.position;
            player.showHistory();
            if (const auto record = saved("Songs/2 Cut.flac"); std::abs(record.position - place) > .01 || record.watched()) {
                qCritical() << "FAIL leaving a song that ended early saves the place it shows" << place << record.position << record.percent();
                return false;
            }
            prefs->setProperty("crossfade", 0);
            player.setVideoPolicy("ask");
            player.setAudioPolicy("ask");
        }
