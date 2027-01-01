            // mpv says that a file is at its end once it has handed everything over, also while it's paused. Whether Player
            // hears that depends on how busy the window is, so it's held here on purpose. Nothing may depend on it.
            const QDir folder(qEnvironmentVariable("PLAYER_QT_PAUSED_END_TEST"));
            auto *prefs = qmlContext(&root)->contextProperty("prefs").value<QObject *>();
            auto *prompt = root.findChild<QObject *>("nextPrompt");
            if (!prefs || !prompt) return false;
            struct System final : DesktopMediaBackend {
                void publish(const DesktopMediaState &, bool) override {}
                void bringForward(QWindow &) override {}
            };
            DesktopMedia media(player, window, [](DesktopMedia &, QWindow &) { return std::make_unique<System>(); });
            const auto is = [&](const char *name) {
                int value = 0;
                return mpv_get_property(player.handle(), name, MPV_FORMAT_FLAG, &value) >= 0 && value;
            };
            // mpv takes a pause a moment after Player sends it. In a song, Player's time can stay a little behind mpv's when the
            // window is busy, so only mpv's counts here.
            const auto standsStill = [&](const char *name) {
                double last = -1;
                QElapsedTimer still;
                return until(name, [&] {
                    double time = -1;
                    mpv_get_property(player.handle(), "time-pos", MPV_FORMAT_DOUBLE, &time);
                    if (!still.isValid() || !is("pause") || time != last) still.start();
                    last = time;
                    return player.paused && still.elapsed() > 100;
                });
            };
            // Until mpv says so, or for a second, as it says nothing at the end of a silent video.
            const auto hold = [&](const auto &done, int limitMs = 1000) {
                QElapsedTimer clock;
                clock.start();
                while (clock.elapsed() < limitMs && !done()) QThread::msleep(5);
            };
            const auto holdToEnd = [&] { hold([&] { return is("eof-reached") && !is("seeking"); }); };
            // mpv pauses by itself once a file has played to its end.
            const auto holdToPause = [&] { hold([&] { return is("pause"); }, 5000); };
            // The first file that opens next. A short one can be over before the next look.
            QString opened;
            QObject openings;
            QObject::connect(&player, &Playback::mediaChanging, &openings, [&](const QString &path) { if (opened.isEmpty()) opened = QFileInfo(path).fileName(); });
            const auto saved = [&](const QString &name) { return PlaybackStore().load(folder.filePath(name)); };
            const auto play = [&](const QString &name, double from) {
                PlaybackStore store;
                auto record = saved(name);
                // Not watched yet. The very start wouldn't count as a place.
                record.updateProgress(1, 34);
                store.save(folder.filePath(name), record);
                player.openAt(folder.filePath(name), from);
                const bool plays = until("a file plays before its paused end", [&] {
                    return player.loaded && player.title == name && !player.paused && player.position > from + .05 && player.position < from + 3;
                });
                opened.clear();
                return plays;
            };
            // Nothing follows and nobody is asked.
            const auto waits = [&](const QString &what, const QString &name, bool busy) {
                QElapsedTimer still;
                still.start();
                bool right = true;
                const bool done = until(qPrintable(what + " stays paused at its end"), [&] {
                    right = right && opened.isEmpty() && player.title == name && player.paused && player.nextFile.isEmpty() && !prompt->property("visible").toBool();
                    return !right || still.elapsed() > 700;
                });
                if (done && right && is("pause")) return true;
                qCritical() << "FAIL" << what << "stays paused at its end" << name << "busy" << busy << "next" << opened << player.nextFile << "paused" << player.paused
                            << is("pause") << player.position << "of" << player.duration;
                return false;
            };
            // It's saved like any video that's paused there. mpv plays the last sound before it pauses, so the time can still go
            // on a little. The subtitles of one file go on for 3 s after its last picture.
            const auto stays = [&](const QString &what, const QString &name, bool busy) {
                if (!waits(what, name, busy)) return false;
                const double end = player.duration - (name == "4 Longer.mkv" ? 3 : 0);
                const auto record = saved(name);
                if (std::abs(player.position - end) < .5 && std::abs(record.position - end) < .5 && record.watched() && record.resumePosition() == 0) return true;
                qCritical() << "FAIL" << what << "is saved at its end" << name << "busy" << busy << player.position << "of" << player.duration
                            << "saved" << record.position << record.percent();
                return false;
            };
            // With and without a busy window.
            const auto pausedAtEnd = [&](const QString &name, bool busy) {
                if (!play(name, 5)) return false;
                player.togglePause();
                if (!standsStill("a file is paused before the jump to its end")) return false;
                player.seek(player.duration);
                if (busy) holdToEnd();
                return stays("a paused file", name, busy);
            };
            const auto finishes = [&](const QString &what, const QString &name, const QString &next) {
                if (until(qPrintable(what + " finishes it"), [&] { return !opened.isEmpty(); }) && opened == next && saved(name).watched()) return true;
                qCritical() << "FAIL" << what << "finishes it" << name << "next" << opened << player.title << player.position << player.paused << saved(name).percent();
                return false;
            };
            // After a jump to 10 s.
            const auto playsOn = [&](const QString &what, const QString &name) {
                if (until(qPrintable(what + " plays on"), [&] { return !player.paused && !is("pause") && player.position > 10.2 && player.position < 12; }) &&
                    opened.isEmpty() && player.title == name) return true;
                qCritical() << "FAIL" << what << "plays on" << name << opened << player.title << player.position << player.paused << is("pause");
                return false;
            };
            player.setVideoPolicy("always");
            player.setAudioPolicy("always");
            prefs->setProperty("crossfade", 0);

            const QString video = "1 Sound.mp4", song = "6 Song.flac";
            const std::vector<std::pair<QString, QString>> files{{video, "2 Silent.mkv"}, {"2 Silent.mkv", "3 Short.mp4"}, {"4 Longer.mkv", "5 Last.mp4"},
                {song, "7 Song.m4a"}, {"7 Song.m4a", "9 Last.flac"}, {"8 Song.mkv", "9 Last.flac"}};
            for (const auto &file : files) for (const bool busy : {false, true}) {
                const QString name = file.first, next = file.second;
                if (!pausedAtEnd(name, busy)) return false;
                player.togglePause();
                if (!finishes("play at a paused end", name, next)) return false;
            }

            // Ways out of there.
            for (const auto &file : {std::pair{video, QString("2 Silent.mkv")}, {song, QString("7 Song.m4a")}}) {
                const QString name = file.first, next = file.second;
                if (!pausedAtEnd(name, true)) return false;
                media.command(MediaCommand::Toggle);
                if (!finishes("the Play/Pause key at a paused end", name, next)) return false;
                if (!pausedAtEnd(name, true)) return false;
                player.stepEpisode(1);
                if (!until("Next leaves a paused end", [&] { return player.loaded && player.title != name && !player.paused; })) return false;
                if (!pausedAtEnd("4 Longer.mkv", true)) return false;
                player.stepEpisode(-1);
                if (!until("Previous leaves a paused end", [&] { return player.loaded && player.title == "3 Short.mp4"; })) return false;

                if (!pausedAtEnd(name, true)) return false;
                player.seek(10);
                // A song's time can be a little before the target.
                if (!until("a jump back from a paused end stays paused", [&] { return player.paused && std::abs(player.position - 10) < .3 && std::abs(saved(name).position - 10) < .3; }))
                    return false;
                player.togglePause();
                if (!until("play goes on after that jump", [&] { return player.title == name && !player.paused && player.position > 10.2 && player.position < 13; })) return false;

                // What main() does when Player quits.
                if (!pausedAtEnd(name, true)) return false;
                player.settledPosition();
                player.save(true);
                if (!stays("a file saved for quitting", name, true)) return false;
                player.showHistory();
                if (!until("a file closes at its paused end", [&] { return !player.loaded && item("historyHome")->isVisible(); })) return false;
                if (const auto record = saved(name); !record.watched() || record.resumePosition() != 0) {
                    qCritical() << "FAIL a file that closes at its paused end is watched" << name << record.position << record.percent();
                    return false;
                }
                player.open(folder.filePath(name));
                if (!until("a file left at its paused end starts over", [&] { return player.title == name && !player.paused && player.position > .1 && player.position < 3; }))
                    return false;

                // Play that comes before the jump has landed does the same as afterwards.
                if (!play(name, 5)) return false;
                player.togglePause();
                if (!standsStill("a file is paused before a jump and a press of play")) return false;
                player.seek(player.duration);
                player.togglePause();
                holdToEnd();
                if (!finishes("play right after a jump to the end", name, next)) return false;

                // The slider, held at the end for a moment.
                if (!play(name, 5)) return false;
                player.togglePause();
                if (!standsStill("a file is paused before a drag")) return false;
                player.beginScrub();
                player.scrub(player.duration);
                holdToEnd();
                QElapsedTimer dragged;
                dragged.start();
                if (!until("the slider is held at the end", [&] { return dragged.elapsed() > 300; })) return false;
                player.endScrub();
                if (!stays("a file dragged", name, true)) return false;
                player.togglePause();
                if (!finishes("play after a drag to the end", name, next)) return false;

                // Whoever lets go of the timing in the sync view didn't pause, so the file goes on, and ends.
                if (!play(name, 5)) return false;
                player.seek(player.duration - .02);
                player.holdFrame();
                holdToEnd();
                dragged.restart();
                if (!until("the timing is held at the end", [&] { return dragged.elapsed() > 300; })) return false;
                if (!opened.isEmpty()) { qCritical() << "FAIL a file finishes while its timing is held" << name << opened; return false; }
                player.releaseFrame();
                if (!finishes("the end of a drag of the timing", name, next)) return false;

                // At its end mpv pauses by itself. When the window is busy, Player can hear of that pause first, but nobody asked for it.
                if (!play(name, name == video ? 31 : 17)) return false;
                if (!until("a file gets close to its end", [&] { return player.duration - player.position < 1; })) return false;
                holdToPause();
                if (!is("pause") || !finishes("an end during which the window is busy", name, next)) return false;
                // A jump in that moment goes on playing from where it lands.
                if (!play(name, name == video ? 31 : 17)) return false;
                if (!until("a file gets close to its end before a jump", [&] { return player.duration - player.position < 1; })) return false;
                holdToPause();
                player.seek(10);
                if (!playsOn("a jump back from an end that Player hasn't heard of yet", name)) return false;

                // Somebody pauses in the last moment. mpv is at the end already, and the last sound is still on its way out.
                for (const bool over : {false, true}) {
                    if (!play(name, name == video ? 31 : 17)) return false;
                    if (!until("a file gets close to its end before a pause", [&] { return player.duration - player.position < 1; })) return false;
                    if (over) holdToPause();
                    else hold([&] { return is("eof-reached"); }, 5000);
                    player.togglePause();
                    if (!stays(over ? "a file paused right after its last sound" : "a file paused during its last sound", name, true)) return false;
                    player.togglePause();
                    if (!finishes("play after a pause in the last moment", name, next)) return false;
                }
            }

            // Asking and never loading what follows wait for play too.
            for (const char *policy : {"ask", "never"}) for (const auto &file : {std::pair{video, QString("2 Silent.mkv")}, {song, QString("7 Song.m4a")}}) {
                const QString name = file.first, next = file.second;
                player.setVideoPolicy(policy);
                player.setAudioPolicy(policy);
                if (!pausedAtEnd(name, true)) return false;
                player.togglePause();
                const bool asks = qstrcmp(policy, "ask") == 0;
                QElapsedTimer ended;
                if (!until("play at a paused end asks or stops there", [&] {
                    if (!player.paused || player.position != player.duration || (asks ? player.nextFile != next : !player.nextFile.isEmpty())) ended.invalidate();
                    else if (!ended.isValid()) ended.start();
                    return ended.isValid() && ended.elapsed() > 300 && opened.isEmpty();
                })) return false;
                player.togglePause();
                if (!until("play then starts the finished file over", [&] { return player.title == name && !player.paused && player.position > .1 && player.position < 3; })) return false;
            }
            player.setVideoPolicy("always");
            player.setAudioPolicy("always");

            // A sleep timer that ends with this file waits for play as well.
            for (const auto &name : {video, song}) {
                if (!play(name, 5)) return false;
                player.sleep.choose(SleepTimer::Episodes1);
                player.togglePause();
                if (!standsStill("a file is paused before the timer's last end")) return false;
                player.seek(player.duration);
                holdToEnd();
                if (!stays("the timer's last file", name, true) || !player.sleep.active()) return false;
                player.togglePause();
                if (!until("the timer stops at the end after play", [&] { return !player.loaded && !player.sleep.active() && item("historyHome")->isVisible(); }) || !saved(name).watched())
                    return false;
            }

            // No other song blends in while this one is paused close to its end.
            prefs->setProperty("crossfade", 4);
            for (const double left : {3., 1., 0.}) for (const bool busy : {false, true}) {
                if (!play(song, 14)) return false;
                player.togglePause();
                if (!standsStill("a song is paused before its blend")) return false;
                player.seek(player.duration - left);
                if (busy) holdToEnd();
                QElapsedTimer still;
                still.start();
                bool alone = true;
                if (!until("a paused song waits where it would blend", [&] {
                    alone = alone && opened.isEmpty() && player.title == song && player.paused && player.audibleHandles().size() == 1;
                    return !alone || still.elapsed() > 1500;
                }) || !alone || std::abs(player.duration - player.position - left) > .5) {
                    qCritical() << "FAIL a paused song waits where it would blend" << left << busy << opened << player.title << player.position << player.paused;
                    return false;
                }
                player.togglePause();
                if (!finishes("play close to the end of a paused song", song, "7 Song.m4a")) return false;
            }
            // Nobody paused a song that blended in, so it finishes. With nothing after it, play then starts it over.
            if (!play("8 Song.mkv", 14) || !finishes("a blend", "8 Song.mkv", "9 Last.flac")) return false;
            if (!until("a song that blended in plays on alone", [&] { return player.title == "9 Last.flac" && player.position > 5 && player.audibleHandles().size() == 1; })) return false;
            player.seek(player.duration - 1);
            if (!until("a song that blended in finishes", [&] { return player.paused && player.position == player.duration && saved("9 Last.flac").watched(); })) return false;
            player.togglePause();
            if (!until("play then starts that song over", [&] { return player.title == "9 Last.flac" && !player.paused && player.position > .1 && player.position < 3; })) return false;
            prefs->setProperty("crossfade", 0);

            // A loop up to the end stays paused, and play goes on from its start. In a song, mpv returns there at once.
            auto &loop = player.abLoop;
            for (const QString &name : {video, song, QString("8 Song.mkv")}) for (const bool busy : {false, true}) {
                if (!play(name, 5)) return false;
                player.togglePause();
                if (!standsStill("a file is paused before its loop")) return false;
                loop.cycle();
                player.seek(8);
                if (!until("a second place for the loop", [&] { return player.paused && std::abs(player.position - 8) < .3; })) return false;
                if (!standsStill("a file is paused at the end of its loop")) return false;
                loop.cycle();
                loop.grab(true);
                loop.drag(10000);
                loop.finishAdjust();
                if (!loop.looping() || loop.end() != player.duration) { qCritical() << "FAIL the loop goes up to the end" << name << loop.start() << loop.end(); return false; }
                const double start = loop.start();
                player.seek(player.duration);
                if (busy) holdToEnd();
                if (!waits("a loop up to the end", name, busy) || !loop.looping()) return false;
                player.togglePause();
                if (!until("play returns to the start of the loop", [&] { return loop.looping() && !player.paused && player.position > start + .1 && player.position < start + 2; }) ||
                    !opened.isEmpty()) return false;
                loop.reset();
            }
            // A start that still waits for its end can get it there.
            for (const auto &name : {video, song}) {
                if (!play(name, 5)) return false;
                loop.cycle();
                player.togglePause();
                if (!standsStill("a file is paused with a waiting loop")) return false;
                player.seek(player.duration);
                holdToEnd();
                if (!stays("a waiting loop", name, true) || !loop.pending()) return false;
                loop.cycle();
                if (!loop.looping()) { qCritical() << "FAIL a loop gets its end at a paused end" << name << loop.start() << loop.end() << player.position; return false; }
                loop.reset();
            }

            // It also stays open at an end it plays to, and play then returns to its start, however late Player hears of that end.
            const auto returns = [&](const char *name, double start) {
                return until(name, [&] { return loop.active() && !player.paused && player.position > start + .1 && player.position < start + 2; }) && opened.isEmpty();
            };
            for (const auto &name : {video, song}) for (const bool late : {false, true}) {
                if (!play(name, name == video ? 31 : 17)) return false;
                loop.cycle();
                const double start = loop.start();
                if (!until("a file with a waiting loop gets close to its end", [&] { return player.duration - player.position < 1; })) return false;
                holdToPause();
                if (!is("pause") || !until("Player hears of an end with a waiting loop", [&] { return player.paused; })) return false;
                // Whoever starts to observe it hears of the end again. Here that comes after Player has stopped there.
                constexpr uint64_t lateReport = 200;
                if (late) mpv_observe_property(player.handle(), lateReport, "eof-reached", MPV_FORMAT_FLAG);
                const bool still = waits("a file with a waiting loop", name, true) && loop.pending();
                mpv_unobserve_property(player.handle(), lateReport);
                if (!still) return false;
                player.togglePause();
                if (!returns("play returns to the start of a waiting loop", start) || !loop.pending()) return false;
                // Nobody presses play at the next end, so it stops there again.
                if (!until("a waiting loop gets to the end again", [&] { return player.paused; }) || !waits("a waiting loop that played again", name, false)) return false;
                loop.reset();
            }

            // Play after a pause and a jump to the end: once, before the jump has landed, twice, and with another jump right
            // after it. Without a loop the file finishes.
            enum class Press { Once, Early, Twice, Jump };
            enum class Kind { None, Waiting, Finished };
            const std::vector<std::pair<QString, QString>> ends{{video, "2 Silent.mkv"}, {"2 Silent.mkv", "3 Short.mp4"}, {"4 Longer.mkv", "5 Last.mp4"}, {song, "7 Song.m4a"}};
            for (const auto kind : {Kind::None, Kind::Waiting, Kind::Finished}) for (const auto &file : ends) for (const auto press : {Press::Once, Press::Early, Press::Twice, Press::Jump}) {
                const QString name = file.first, next = file.second;
                if (press != Press::Once && name != video && name != song) continue;
                if (!play(name, 5)) return false;
                if (kind != Kind::None) loop.cycle();
                player.togglePause();
                if (!standsStill("a file is paused before a press at its end")) return false;
                if (kind == Kind::Finished) {
                    player.seek(8);
                    if (!until("a later place for the loop", [&] { return player.paused && std::abs(player.position - 8) < .3; })) return false;
                    loop.cycle();
                    loop.grab(true);
                    loop.drag(10000);
                    loop.finishAdjust();
                    if (!loop.looping()) return false;
                }
                const double start = loop.start();
                player.seek(player.duration);
                if (press != Press::Early && !waits("a file before a press at its end", name, false)) return false;
                player.togglePause();
                if (press == Press::Twice) {
                    player.togglePause();
                    if (!waits("a file after two presses at its end", name, false)) return false;
                    player.togglePause();
                }
                bool right = false;
                if (press == Press::Jump) {
                    // Told to play, mpv pauses at the end again. Player can't know that yet.
                    QThread::msleep(100);
                    player.seek(10);
                    right = playsOn("a jump right after play at a paused end", name);
                } else if (kind == Kind::None) right = finishes("a press of play at a paused end", name, next);
                else right = returns("a press of play at a paused end returns to the loop's start", start) && loop.pending() == (kind == Kind::Waiting);
                if (!right) {
                    qCritical() << "FAIL a press at a paused end" << name << "loop" << int(kind) << "press" << int(press) << opened << player.title << player.position << player.paused;
                    return false;
                }
                loop.reset();
            }

            // A cut file has nothing left to play there. The first press of play finds that out, and the second starts it over.
            // Two quick presses while the window is busy leave it paused. mpv then says that it's at the end before it says
            // where the jump landed.
            enum class Landing { Free, Busy, Pressed };
            for (const auto landing : {Landing::Free, Landing::Busy, Landing::Pressed}) {
                const auto cut = QFileInfo(folder.filePath("../Sound/Cut.mkv")).canonicalFilePath();
                player.openAt(cut, 10);
                if (!until("a cut video plays before a jump to its end", [&] { return player.path() == cut && player.loaded && !player.paused && player.position > 10.05 && player.position < 13; }))
                    return false;
                player.togglePause();
                if (!standsStill("a cut video is paused before the jump")) return false;
                player.seek(31);
                if (landing != Landing::Free) holdToEnd();
                if (landing == Landing::Pressed) for (int press = 0; press < 2; ++press) player.togglePause();
                const auto last = [&] {
                    QElapsedTimer still;
                    return until("a cut video stays at its last picture", [&] {
                        if (!player.paused || player.position < 13 || player.position > 14 || PlaybackStore().load(cut).watched()) still.invalidate();
                        else if (!still.isValid()) still.start();
                        return still.isValid() && still.elapsed() > 500;
                    });
                };
                if (!last()) return false;
                player.togglePause();
                if (!last()) return false;
                player.togglePause();
                if (!until("the second press starts a cut video over", [&] { return !player.paused && player.position > .1 && player.position < 3; })) return false;
            }

            // mpv can also say that it's at the end before it says where a jump landed. Player then waits for that.
            const auto endFirst = [&](double target) {
                player.seek(target);
                holdToEnd();
                PlaybackProbe::askIfEnded(player);
            };
            int changes = 0;
            QObject::connect(&player, &Playback::mediaChanging, &openings, [&] { ++changes; });
            const auto goesOnOnce = [&](const QString &what, const QString &name, const QString &next) {
                if (!finishes(what, name, next)) return false;
                if (until(qPrintable(what + " opens one file"), [&] { return player.title == next && !player.paused && player.position > 1; }) && changes == 1) return true;
                qCritical() << "FAIL" << what << "opens one file" << name << "next" << player.title << player.position << "files opened" << changes;
                return false;
            };
            // A jump past the end while the file plays goes on to the next one, whatever mpv says first.
            for (const auto &file : {std::pair{video, QString("2 Silent.mkv")}, {QString("4 Longer.mkv"), QString("5 Last.mp4")}, {song, QString("7 Song.m4a")}, {QString("8 Song.mkv"), QString("9 Last.flac")}})
                for (const bool first : {false, true}) {
                    if (!play(file.first, 5)) return false;
                    changes = 0;
                    if (first) endFirst(player.duration);
                    else player.seek(player.duration);
                    if (!goesOnOnce(first ? "a jump past the end, with the end first," : "a jump past the end", file.first, file.second)) return false;
                }
            // Without a time from mpv, Player looks for the end itself. A file that somebody paused stays there until play.
            for (const auto &file : {std::pair{video, QString("2 Silent.mkv")}, {song, QString("7 Song.m4a")}}) for (const bool paused : {false, true}) {
                if (!play(file.first, 5)) return false;
                if (paused) {
                    player.togglePause();
                    if (!standsStill("a file is paused before a jump without a time")) return false;
                }
                changes = 0;
                endFirst(player.duration);
                PlaybackProbe::askForNoTime(player);
                if (paused) {
                    if (!stays("a paused file without a time", file.first, true)) return false;
                    player.togglePause();
                }
                if (!goesOnOnce("an end without a time", file.first, file.second)) return false;
            }
            // A new jump, or another file, while Player waits for the landing. The old answers don't count any more.
            for (const auto &name : {video, song}) for (const bool another : {false, true}) {
                if (!play(name, 5)) return false;
                changes = 0;
                const QString chosen = "5 Last.mp4";
                bool waited = false;
                QObject meanwhile;
                QObject::connect(&player, &Playback::changed, &meanwhile, [&] {
                    if (waited || !PlaybackProbe::waitsForLanding(player)) return;
                    waited = true;
                    if (another) player.open(folder.filePath(chosen));
                    else player.seek(10);
                });
                // Their answers come when the other file has taken over.
                QObject::connect(&player, &Playback::mediaChanging, &meanwhile, [&] {
                    PlaybackProbe::askIfEnded(player);
                    PlaybackProbe::askForPosition(player);
                });
                endFirst(player.duration);
                if (!until("Player waits for the landing of a jump", [&] { return waited; })) return false;
                const bool right = another
                    ? until("another file opens while Player waits for a landing", [&] { return player.title == chosen && !player.paused && player.position > 1 && player.position < 3; }) && changes == 1
                    : playsOn("a new jump while Player waits for a landing", name) && changes == 0 && !saved(name).watched();
                if (!right) {
                    qCritical() << "FAIL old answers don't count" << name << "another file" << another << player.title << player.position << "files opened" << changes;
                    return false;
                }
            }
            player.showHistory();
            player.setVideoPolicy("ask");
            player.setAudioPolicy("ask");
