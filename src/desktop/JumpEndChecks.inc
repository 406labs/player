        {
            // Jumps past the data of a download that stopped, and close to the end of whole files. The next file would start by itself.
            const QDir folder(QFileInfo(originalFile).dir().filePath("Jumps"));
            auto *prefs = qmlContext(&root)->contextProperty("prefs").value<QObject *>();
            auto *segments = qobject_cast<Segments *>(qmlContext(&root)->contextProperty("segments").value<QObject *>());
            auto *track = item("progressTrack");
            if (!segments || !track) return false;
            const auto saved = [&](const QString &name) { return PlaybackStore().load(folder.filePath(name)); };
            player.setVideoPolicy("always");
            player.setAudioPolicy("always");
            prefs->setProperty("crossfade", 0);
            const auto play = [&](const QString &name, double from) {
                player.openAt(folder.filePath(name), from);
                return until("a file to jump in plays", [&] {
                    return player.loaded && player.title == QFileInfo(name).fileName() && !player.paused &&
                        player.position > from + .05 && player.position < from + 3;
                });
            };
            const auto engineTime = [&] {
                double time = -1;
                mpv_get_property(player.handle(), "time-pos", MPV_FORMAT_DOUBLE, &time);
                return time;
            };
            const QString cut = "1 Cut.mp4";
            const auto open = [&] {
                const auto record = saved(cut);
                return player.loaded && player.title == cut && !record.watched() && player.nextFile.isEmpty() && !prompt->property("visible").toBool();
            };
            // A box in the middle of the picture is red, and blue from 12.5 s on.
            const auto middle = [&] {
                return capture().pixelColor(video->mapToScene({video->width() / 2, video->height() / 2}).toPoint());
            };
            // Nothing is at the target, so playback is back where it was and goes on as if nobody had jumped.
            const auto returns = [&](const QString &how, double from, double to, bool paused) {
                QElapsedTimer steady;
                QColor wrong;
                const bool back = until(qPrintable(how + (paused ? " past the data of a paused video" : " past the data of a video") + " changes nothing"), [&] {
                    const double time = engineTime();
                    // Until playback gets there by itself, neither black nor the last picture shows up.
                    const bool later = player.position > 12.4 && player.position < 14 && std::abs(time - player.position) < .5;
                    if (const auto color = middle(); !wrong.isValid() && !later && color.red() < color.blue() + 100) wrong = color;
                    if (!open() || player.paused != paused || player.position < from - .1 || player.position > to || std::abs(time - player.position) > .5) steady.invalidate();
                    else if (!steady.isValid()) steady.start();
                    return steady.isValid() && steady.elapsed() > 250;
                }, nullptr, 8000);
                const auto record = saved(cut);
                if (wrong.isValid()) { qCritical() << "FAIL" << how << "shows another picture" << wrong; return false; }
                if (back && open() && record.position < to) return true;
                qCritical() << "FAIL" << how << player.title << player.position << "mpv" << engineTime() << "of" << player.duration << "paused" << player.paused
                            << "saved" << record.position << record.percent() << "%, next" << player.nextFile;
                return false;
            };
            // The missing part starts at 13.6 s.
            const auto stops = [&] {
                const auto stopped = [&] {
                    const auto record = saved(cut);
                    return open() && player.paused && player.position > 13 && player.position < 14 && std::abs(record.position - player.position) < .5;
                };
                return until("the video then stops where its data ends", stopped) &&
                    scansDone("folder scans finish after a jump past the data") && stopped();
            };
            const auto at = [&](double time) { return track->mapToScene({track->width() * time / player.duration, track->height() / 2}); };
            const auto press = [&](double time) {
                mouse(at(time), QEvent::MouseMove, Qt::NoButton);
                mouse(at(time), QEvent::MouseButtonPress, Qt::LeftButton);
            };
            const auto release = [&](double time) { mouse(at(time), QEvent::MouseButtonRelease, Qt::NoButton); };
            const std::vector<std::pair<QString, std::function<void()>>> ways{
                {"a click", [&] { press(20); release(20); }},
                // mpv has nothing there either, but a jump this close to the end would make a whole file watched.
                {"a click just before the end", [&] { press(31); release(31); }},
                {"a click on the end", [&] { player.scrub(player.duration); }},
                {"a drag", [&] {
                    press(player.position);
                    for (const double time : {15., 18., 21.}) mouse(at(time), QEvent::MouseMove, Qt::LeftButton);
                    release(21);
                }},
                {"a drag just before the end", [&] {
                    press(player.position);
                    for (const double time : {18., 25., 32.}) mouse(at(time), QEvent::MouseMove, Qt::LeftButton);
                    release(32);
                }},
                {"a key", [&] { keyPress(Qt::Key_Right); }},
                {"two keys", [&] { keyPress(Qt::Key_Right); keyPress(Qt::Key_Right); }},
                {"the next chapter", [&] { player.navigation.chapter(1); }},
            };
            // What mpv gives as its time differs from jump to jump, so once isn't enough.
            for (int round = 0; round < 2; ++round) {
                for (const auto &[how, jump] : ways) {
                    if (!play(cut, 10)) return false;
                    const double from = player.position;
                    jump();
                    if (!returns(how, from, 13, false)) return false;
                }
            }
            if (!stops()) return false;
            for (const auto &[how, jump] : ways) {
                if (!play(cut, 10)) return false;
                player.togglePause();
                if (!stopped("the video is paused before the jump")) return false;
                const double from = player.position;
                jump();
                if (!returns(how, from, from + .1, true)) return false;
                player.togglePause();
                if (!until("the video plays on after the jump", [&] { return !player.paused && engineTime() > from + .2 && engineTime() < 13; })) return false;
            }
            // An MKV has its last picture there. mpv doesn't say so while it's paused, and Player finds out before its time limit of 3 s.
            for (const QString name : {"Early/2 Cut.mkv", "Jumps/Sound/Cut.mkv"}) for (const double target : {20., 31., 34.}) {
                const auto path = QFileInfo(originalFile).dir().filePath(name);
                const auto atLastPicture = [&] {
                    const auto record = PlaybackStore().load(path);
                    return player.paused && player.position > 13 && player.position < 14 && std::abs(record.position - player.position) < .5 && !record.watched();
                };
                player.openAt(path, 10);
                if (!until("a cut MKV plays", [&] {
                    return player.loaded && player.title == QFileInfo(name).fileName() && !player.paused && player.position > 10.05 && player.position < 13;
                })) return false;
                player.togglePause();
                if (!stopped("the MKV is paused before the jump")) return false;
                player.seek(target);
                if (!until("a jump past the data of a paused MKV shows its last picture", atLastPicture, nullptr, 2000)) {
                    qCritical() << "FAIL a paused MKV after a jump to" << target << name << player.position << "mpv" << engineTime();
                    return false;
                }
                const auto startsOver = [&] { return !player.paused && engineTime() > .1 && engineTime() < 3; };
                player.togglePause();
                QElapsedTimer still;
                // If the window was busy during the jump, Player already knows that nothing follows.
                if (!until("play has nothing left there", [&] {
                    if (!atLastPicture()) still.invalidate();
                    else if (!still.isValid()) still.start();
                    return startsOver() || (still.isValid() && still.elapsed() > 500);
                })) return false;
                if (player.paused) player.togglePause();
                if (!until("play then starts the MKV over", startsOver)) return false;
            }
            // A cut song has nothing there, which mpv doesn't say either while Player looks at its last seconds, paused.
            for (const double target : {15., 19., 20.}) {
                const auto path = QFileInfo(originalFile).dir().filePath("Early/Songs/2 Cut.flac");
                player.openAt(path, 2);
                if (!until("a cut song plays", [&] { return player.loaded && player.title == "2 Cut.flac" && !player.paused && player.position > 2.05 && player.position < 4; })) return false;
                player.seek(target);
                if (!until("a jump past the data of a song goes back soon", [&] {
                    return player.title == "2 Cut.flac" && !player.paused && player.position > 2 && player.position < 6 && std::abs(engineTime() - player.position) < .5;
                }, nullptr, 2000) || PlaybackStore().load(path).watched()) {
                    qCritical() << "FAIL a cut song after a jump to" << target << player.title << player.position << "mpv" << engineTime();
                    return false;
                }
            }
            // Skip buttons, and segments skipped by themselves, which are tried once.
            segments->assume(folder.filePath(cut), {{{10.3, 20}, EpisodeAudio::Kind::Intro}});
            for (const bool automatic : {false, true}) {
                segments->setProperty("autoIntro", automatic);
                if (!play(cut, 10)) return false;
                if (!automatic) {
                    if (!until("the opening offers to skip it", [&] { return segments->active() == 1 && item("skipSegment")->isVisible(); })) return false;
                    click(item("skipSegment"), .5);
                } else if (!until("the opening is skipped by itself", [&] { return feedbackMessage->property("text") == "Intro skipped"; })) return false;
                if (!returns(automatic ? "an automatic skip" : "a Skip button", 10, 13.7, false) || !stops()) return false;
            }
            segments->setProperty("autoIntro", false);
            segments->assume(folder.filePath(cut), {});

            // Two jumps in a row, where one of them finds something.
            if (!play(cut, 10)) return false;
            player.seek(25);
            player.seek(4);
            if (!until("a jump right after one past the data lands", [&] {
                return open() && !player.paused && player.position > 4.2 && player.position < 6 && std::abs(engineTime() - player.position) < .5;
            })) return false;
            player.seek(8);
            player.seek(25);
            if (!returns("a jump right after another one", 3.9, 9.5, false)) return false;
            // A held slider decides nothing, and where it is released counts.
            for (const double to : {7., 25.}) {
                if (!play(cut, 10)) return false;
                press(player.position);
                for (const double time : {20., 33., 25.}) mouse(at(time), QEvent::MouseMove, Qt::LeftButton);
                QElapsedTimer held;
                held.start();
                bool still = true;
                if (!until("the slider is held past the data", [&] { still = still && open() && timeline->property("pressed").toBool(); return held.elapsed() > 3500; }) || !still) {
                    qCritical() << "FAIL a held slider decides nothing" << player.title << player.position;
                    return false;
                }
                mouse(at(to), QEvent::MouseMove, Qt::LeftButton);
                release(to);
                if (!returns(to < 10 ? "a drag that comes back" : "a drag held for a while", to < 10 ? 7 : 10, to < 10 ? 9.5 : 13, false)) return false;
            }
            // A pause while Player still looks for something at the target.
            if (!play(cut, 10)) return false;
            player.seek(32);
            player.togglePause();
            if (!returns("a jump followed by a pause", 9.9, 11, true)) return false;
            // A loop that waits for its end stays, and one the jump leaves is gone, as after any other jump.
            // Nobody presses L and jumps in the same moment, but on a slow machine these lines would.
            if (!play(cut, 10) || !loopKey() || !player.abLoop.pending() ||
                !until("playback passes the start of the loop", [&] { return player.position > player.abLoop.start(); })) return false;
            player.seek(32);
            if (!returns("a jump during a loop without an end", 10, 13, false)) return false;
            if (!player.abLoop.pending() || !loopKey() || !player.abLoop.looping()) {
                qCritical() << "FAIL a jump past the data keeps the start of a loop" << player.abLoop.start() << player.abLoop.end() << player.position;
                return false;
            }
            player.seek(32);
            if (!returns("a jump out of a loop", 9.9, 13.7, false)) return false;
            if (player.abLoop.active()) { qCritical("FAIL a jump past the data leaves a loop"); return false; }
            // Without a place before the jump, it starts from the beginning.
            for (const double place : {20., 31.}) {
                PlaybackStore store;
                auto record = saved(cut);
                record.updateProgress(place, 34);
                store.save(folder.filePath(cut), record);
                player.openAt(folder.filePath(cut), place);
                if (!until("a video whose place is missing starts from the beginning", [&] {
                    return open() && !player.paused && player.position > .1 && player.position < 3 && std::abs(engineTime() - player.position) < .5;
                })) return false;
            }
            player.seek(12.5);
            if (!stops()) return false;
            player.togglePause();
            if (!until("play starts it over where its data ends", [&] { return !player.paused && engineTime() > .1 && engineTime() < 3; })) return false;
            // The download goes on.
            {
                const auto growing = folder.filePath("3 Growing.mp4");
                QFile whole(folder.filePath("2 Whole.mp4")), part(growing);
                if (!QFile::copy(folder.filePath(cut), growing) || !whole.open(QIODevice::ReadOnly)) return false;
                if (!play("3 Growing.mp4", 10)) return false;
                player.seek(20);
                if (!until("a jump past what has been downloaded goes back", [&] { return !player.paused && engineTime() > 9.9 && engineTime() < 12 && player.position < 12; }))
                    return false;
                if (!part.open(QIODevice::Append) || !whole.seek(part.size()) || part.write(whole.readAll()) < 0) return false;
                part.close();
                player.seek(20);
                if (!until("the same jump lands once that part is there", [&] {
                    return !player.paused && engineTime() > 20.2 && player.position > 20.2 && player.position < 23;
                })) return false;
                player.seek(33.5);
                if (!until("the downloaded video finishes", [&] { return saved("3 Growing.mp4").watched(); }) ||
                    !scansDone("folder scans finish after the download")) return false;
                player.showHistory();
            }
            // On a slow drive, nothing there and nothing there yet look the same until mpv has read it. Reads of the part
            // that the cut file lacks wait here until they are let through.
            {
                static std::atomic<bool> held;
                static std::atomic<qint64> limit;
                limit = QFileInfo(folder.filePath(cut)).size();
                mpv_stream_cb_add_ro(player.handle(), "late", nullptr, [](void *, char *address, mpv_stream_cb_info *info) -> int {
                    auto file = std::make_unique<QFile>(QString::fromUtf8(address + qstrlen("late://")));
                    if (!file->open(QIODevice::ReadOnly)) return MPV_ERROR_LOADING_FAILED;
                    info->cookie = file.release();
                    info->read_fn = [](void *cookie, char *data, uint64_t size) -> int64_t {
                        auto *file = static_cast<QFile *>(cookie);
                        // In larger steps, mpv reads the whole video when it opens.
                        size = qMin<uint64_t>(size, 65536);
                        if (file->pos() + qint64(size) > limit)
                            for (const QDeadlineTimer longest(15000); held && !longest.hasExpired();) QThread::msleep(1);
                        return file->read(data, qint64(size));
                    };
                    info->seek_fn = [](void *cookie, int64_t offset) -> int64_t {
                        return static_cast<QFile *>(cookie)->seek(offset) ? offset : int64_t(MPV_ERROR_GENERIC);
                    };
                    info->size_fn = [](void *cookie) -> int64_t { return static_cast<QFile *>(cookie)->size(); };
                    info->close_fn = [](void *cookie) { delete static_cast<QFile *>(cookie); };
                    return 0;
                });
                const std::unique_ptr<mpv_handle, void (*)(mpv_handle *)> watcher(mpv_create_weak_client(player.handle(), "late"), mpv_destroy);
                mpv_hook_add(watcher.get(), 0, "on_load", 0);
                const auto playsLate = [&](const QString &name) {
                    const auto path = folder.filePath(name).toUtf8();
                    return until("a video on a slow drive plays", [&] {
                        while (const auto *event = mpv_wait_event(watcher.get(), 0)) {
                            if (event->event_id == MPV_EVENT_NONE || event->event_id == MPV_EVENT_SHUTDOWN) break;
                            if (event->event_id != MPV_EVENT_HOOK) continue;
                            mpv_set_property_string(watcher.get(), "stream-open-filename", ("late://" + path).constData());
                            mpv_hook_continue(watcher.get(), static_cast<mpv_event_hook *>(event->data)->id);
                        }
                        return player.loaded && player.title == name && !player.paused && player.position > 10.05 && player.position < 13;
                    });
                };
                for (const auto &jump : {std::pair(QString("2 Whole.mp4"), 20.), {cut, 20.}, {QString("2 Whole.mp4"), 31.}, {cut, 31.}}) {
                    const auto name = jump.first;
                    const double target = jump.second;
                    player.openAt(folder.filePath(name), 10);
                    if (!playsLate(name)) return false;
                    held = true;
                    player.seek(target);
                    QElapsedTimer waited;
                    waited.start();
                    bool undecided = true;
                    if (!until("a jump on a slow drive waits", [&] {
                        undecided = undecided && player.title == name && player.position == target && !player.paused && !saved(name).watched();
                        return waited.elapsed() > 3500;
                    }) || !undecided) {
                        qCritical() << "FAIL a slow drive decides nothing" << name << player.title << player.position << player.paused;
                        return false;
                    }
                    held = false;
                    if (name == cut) {
                        if (!returns("a jump on a slow drive", 10, 13, false)) return false;
                    } else if (!until("the jump lands once the drive answers", [&] {
                        return player.title == name && !player.paused && engineTime() > target + .2 && player.position > target + .2 && player.position < target + 3;
                    })) return false;
                }
                // While a file takes its time to open, a card says so. It stays until something was found, and not only until
                // mpv got to a place that has nothing. Player hears about that place from mpv before it knows.
                const auto opensLate = [&](const QString &name, double place, double *landed) {
                    std::uint64_t hook = 0;
                    player.showHistory();
                    player.openAt(folder.filePath(name), place);
                    if (!until("a card shows while a file takes its time to open", [&] {
                        while (const auto *event = mpv_wait_event(watcher.get(), 0)) {
                            if (event->event_id == MPV_EVENT_NONE || event->event_id == MPV_EVENT_SHUTDOWN) break;
                            if (event->event_id == MPV_EVENT_HOOK) hook = static_cast<mpv_event_hook *>(event->data)->id;
                        }
                        return hook && player.openingName == QFileInfo(name).fileName();
                    })) return false;
                    QObject card;
                    QObject::connect(&player, &Playback::openingNameChanged, &card, [&] { if (*landed < 0) *landed = player.position; });
                    mpv_hook_continue(watcher.get(), hook);
                    return until("the card goes when the file has opened", [&] { return *landed >= 0 && player.openingName.isEmpty(); });
                };
                for (const auto &missing : {std::pair(cut, 20.), {cut, 31.}, {QString("../Early/Songs/2 Cut.flac"), 15.}, {"../Early/Songs/2 Cut.flac", 19.}}) {
                    double landed = -1;
                    if (!opensLate(missing.first, missing.second, &landed)) return false;
                    if (!until("a file whose place is missing opens at the beginning", [&] {
                        return !player.paused && player.position > .1 && player.position < 3 && std::abs(engineTime() - player.position) < .5;
                    }) || landed > 1 || saved(missing.first).watched()) {
                        qCritical() << "FAIL the card stays until a file is where it opens" << missing.first << missing.second << landed << player.position << player.paused;
                        return false;
                    }
                }
                {
                    double landed = -1;
                    player.setVideoPolicy("never");
                    player.setAudioPolicy("never");
                    if (!opensLate("Music/4 Song.mkv", 20, &landed) ||
                        !until("a song opened at its very end finishes", [&] { return player.paused && saved("Music/4 Song.mkv").watched(); })) return false;
                    player.setVideoPolicy("always");
                    player.setAudioPolicy("always");
                }
                // Whoever leaves before the drive has answered jumped to the end on purpose. That counts, but not in a file
                // that has already turned out to have nothing there.
                for (const bool missing : {false, true}) {
                    const QString name = missing ? cut : "2 Whole.mp4", next = missing ? "2 Whole.mp4" : cut;
                    PlaybackStore store;
                    auto record = saved(name);
                    record.updateProgress(3, 34);
                    store.save(folder.filePath(name), record);
                    player.openAt(folder.filePath(name), 10);
                    if (!playsLate(name)) return false;
                    if (missing) {
                        player.seek(20);
                        if (!returns("the first jump", 10, 13, false)) return false;
                    }
                    held = true;
                    player.seek(31);
                    player.openAt(folder.filePath(next), 10);
                    if (!until("another video opens during the jump", [&] { return player.title == next; })) return false;
                    const auto left = saved(name);
                    held = false;
                    if (left.watched() == missing) {
                        qCritical() << "FAIL a jump close to the end counts when the file is left" << name << left.position << "of" << left.duration;
                        return false;
                    }
                    if (!playsLate(next)) return false;
                }
                player.showHistory();
            }
            // Whole files finish as before after a jump close to their end, or to a place where only their length goes on.
            // In the last song, mpv finds nothing at the very end either.
            const std::vector<std::pair<QString, QString>> whole{
                {"1 Sound.mp4", "2 Silent.mkv"}, {"2 Silent.mkv", "3 Short.mp4"}, {"3 Short.mp4", "4 Longer.mkv"}, {"4 Longer.mkv", "5 Last.mp4"},
                {"6 Song.flac", "7 Song.m4a"}, {"7 Song.m4a", "9 Last.flac"}, {"8 Song.mkv", "9 Last.flac"}};
            // A short file can be over before the next look, so the first one that opens is noted.
            QString opened;
            QObject openings;
            QObject::connect(&player, &Playback::mediaChanging, &openings, [&](const QString &path) { if (opened.isEmpty()) opened = QFileInfo(path).fileName(); });
            for (const auto &[file, following] : whole) {
                const QString name = "Whole/" + file, next = following;
                for (const double left : {1., .02, 0.}) {
                    PlaybackStore store;
                    auto record = saved(name);
                    record.updateProgress(0, 34);
                    store.save(folder.filePath(name), record);
                    player.openAt(folder.filePath(name), 0);
                    if (!until("a whole file opens", [&] {
                        return player.loaded && player.title == QFileInfo(name).fileName() && player.position < 3 && engineTime() > .1;
                    })) return false;
                    const double target = qMax(0., player.duration - left);
                    opened.clear();
                    player.scrub(target);
                    if (!until("a whole file finishes after a jump close to its end", [&] { return !opened.isEmpty(); }) || opened != next || !saved(name).watched()) {
                        qCritical() << "FAIL" << name << "after a jump to" << target << opened << player.title << player.position << "of" << player.duration << saved(name).percent();
                        return false;
                    }
                }
            }
            // A paused video stays paused there, at its last picture, and play finishes it.
            struct Paused { QString file, following; double last; };
            for (const auto &video : {Paused{"1 Sound.mp4", "2 Silent.mkv", 33.9}, {"2 Silent.mkv", "3 Short.mp4", 33.9}, {"4 Longer.mkv", "5 Last.mp4", 11.9}}) {
                const auto &file = video.file;
                PlaybackStore store;
                auto record = saved("Whole/" + file);
                record.updateProgress(0, 34);
                store.save(folder.filePath("Whole/" + file), record);
                if (!play("Whole/" + file, 5)) return false;
                player.togglePause();
                if (!stopped("a whole video is paused before the jump")) return false;
                player.seek(player.duration);
                QElapsedTimer still;
                if (!until("a paused video stays at its last picture", [&] {
                    if (player.title != file || !player.paused || std::abs(player.position - video.last) > .2) still.invalidate();
                    else if (!still.isValid()) still.start();
                    return still.isValid() && still.elapsed() > 500;
                }, nullptr, 2500)) return false;
                opened.clear();
                player.togglePause();
                if (!until("play then finishes the video", [&] { return !opened.isEmpty(); }) || opened != video.following || !saved("Whole/" + file).watched()) {
                    qCritical() << "FAIL" << file << opened << player.title << player.position << "mpv" << engineTime() << player.paused;
                    return false;
                }
            }
            // Sound that goes on after the last picture is heard to its end, and only then the next video starts.
            struct Music { QString file, following; double target; bool paused; };
            for (const auto &music : {Music{"1 Longer.mkv", "2 Longer.mp4", 8, false}, {"1 Longer.mkv", "2 Longer.mp4", 13, false}, {"2 Longer.mp4", "3 Last.mp4", 13, false},
                                      {"1 Longer.mkv", "2 Longer.mp4", 13, true}, {"2 Longer.mp4", "3 Last.mp4", 8, true}}) {
                if (!play("Music/" + music.file, 1)) return false;
                if (music.paused) {
                    player.togglePause();
                    if (!stopped("a video with more sound is paused before the jump")) return false;
                }
                player.seek(music.target);
                QElapsedTimer still, sounds;
                if (music.paused) {
                    if (!until("a paused video stays where only its sound goes on", [&] {
                        if (player.title != music.file || !player.paused || std::abs(player.position - music.target) > .6) still.invalidate();
                        else if (!still.isValid()) still.start();
                        return still.isValid() && still.elapsed() > 500;
                    }, nullptr, 2500)) return false;
                    player.togglePause();
                }
                sounds.start();
                // Read in the moment Player leaves the file, since the last look before that can be long ago. The output still plays
                // the rest then, 0.4 s here, before the next file opens.
                double heard = -1;
                qint64 took = 0;
                QObject leaving;
                QObject::connect(&player, &Playback::mediaChanging, &leaving, [&] {
                    if (heard >= 0) return;
                    took = sounds.elapsed();
                    heard = engineTime();
                });
                const bool next = until("the next video starts after the sound", [&] { return player.title == music.following; }, nullptr, 20000);
                if (!next || heard < 15.5 || took < (15.5 - music.target) * 1000) {
                    qCritical() << "FAIL sound after the last picture plays to its end" << music.file << music.target << music.paused << heard << took << player.title << player.position;
                    return false;
                }
            }
            player.showHistory();
            player.setVideoPolicy("ask");
            player.setAudioPolicy("ask");
        }
