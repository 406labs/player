            // Told to continue at its end, mpv pauses again in the same step. It was paused before too, so it has no other
            // value to report. Player still has to show it.
            const QDir folder(qEnvironmentVariable("PLAYER_QT_CONTINUE_TEST"));
            const auto file = [&](const char *name) { return QFileInfo(folder.filePath(name)).canonicalFilePath(); };
            // Stands in for the system, which shows the state, sends the key and keeps the display awake.
            struct System final : DesktopMediaBackend {
                DesktopMediaState &shown;
                explicit System(DesktopMediaState &state) : shown(state) {}
                void publish(const DesktopMediaState &state, bool) override { shown = state; }
                void bringForward(QWindow &) override {}
            };
            DesktopMediaState shown;
            DesktopMedia media(player, window, [&](DesktopMedia &, QWindow &) { return std::make_unique<System>(shown); });
            const auto is = [&](const char *name) {
                int value = 0;
                return mpv_get_property(player.handle(), name, MPV_FORMAT_FLAG, &value) >= 0 && value;
            };
            // With a window that's busy until mpv waits at the end, Player always continues a file there.
            const auto keepBusy = [&] {
                QElapsedTimer clock, standing;
                clock.start();
                while (clock.elapsed() < 10000) {
                    QThread::msleep(5);
                    // mpv can hold a seek back for up to 0.3 s.
                    if (!is("eof-reached") || is("seeking")) standing.invalidate();
                    else if (!standing.isValid()) standing.start();
                    else if (standing.elapsed() > 500) return;
                }
            };
            const auto plays = [&](const QString &path, double from) {
                player.openAt(path, from);
                return until("a file plays before it's continued at its end", [&] {
                    return player.loaded && player.path() == path && !player.paused && player.position > from;
                });
            };
            const auto stops = [&](const char *name) {
                // Player also looks for itself 3 s after a jump, which would hide a missing report.
                QElapsedTimer standing;
                if (until(name, [&] {
                    if (!player.paused || !shown.paused || shown.inhibitSleep() || !is("pause")) standing.invalidate();
                    else if (!standing.isValid()) standing.start();
                    return standing.isValid() && standing.elapsed() > 200;
                }, nullptr, 1500)) return true;
                qCritical() << "FAIL Player shows what mpv does" << name << "mpv" << is("pause") << "Player" << player.paused
                            << "the system" << shown.paused << "display kept awake" << shown.inhibitSleep();
                return false;
            };

            // A few quick presses end in the last one, and nothing else shows meanwhile.
            if (!plays(file("Show/Show S01E02.mkv"), 5)) return false;
            for (const int presses : {2, 3, 4, 5}) for (const int apart : {0, 3, 15}) {
                bool expected = player.paused, right = true;
                QObject watcher;
                QObject::connect(&player, &Playback::changed, &watcher, [&] { right &= player.paused == expected; });
                for (int press = 0; press < presses; ++press) {
                    expected = !expected;
                    player.togglePause();
                    if (!apart) continue;
                    processSmokeEvents();
                    QThread::msleep(apart);
                }
                QElapsedTimer clock;
                clock.start();
                if (!until("quick presses of play and pause settle", [&] { return clock.elapsed() > 200; })) return false;
                if (!right || player.paused != expected || is("pause") != expected) {
                    qCritical() << "FAIL quick presses of play and pause end in the last one" << presses << apart << right << expected << player.paused << is("pause");
                    return false;
                }
            }

            if (!player.paused) player.togglePause();
            player.seek(player.duration - .02);
            if (!until("a paused video waits at its end", [&] { return is("eof-reached") && !is("seeking"); })) return false;
            player.togglePause();
            if (!stops("play at the end of a video shows that it stopped")) return false;

            // On play, Player also asks for the end itself. After a drag of the timing, only mpv's report tells.
            if (!plays(file("Show/Show S01E02.mkv"), 5)) return false;
            player.seek(player.duration - .02);
            player.holdFrame();
            QElapsedTimer held;
            held.start();
            if (!until("a video waits at its end during a drag of its timing", [&] {
                return is("eof-reached") && !is("seeking") && held.elapsed() > 500;
            })) return false;
            player.releaseFrame();
            if (!stops("the end of a drag at the end of a video shows that it stopped")) return false;

            // This download stopped before 30.5 s.
            const auto cut = file("Cut/Show S01E01.mkv");
            PlaybackRecord record;
            record.position = 30.5;
            record.duration = 60;
            if (!PlaybackStore().save(cut, record)) return false;
            {
                QObject opening;
                QObject::connect(&player, &Playback::mediaReady, &opening, keepBusy);
                player.open(cut);
                if (!until("a video without data at its saved place opens", [&] { return player.loaded && player.path() == cut; })) return false;
                if (!stops("a video that ends as it opens shows that it stopped")) return false;
            }
            struct Way {
                const char *name;
                std::function<void()> stop, resume;
            };
            const auto pause = [&] { player.togglePause(); player.seek(30.5); };
            for (const auto &[name, stop, resume] : std::initializer_list<Way>{
                {"a video that ends at the press of the button shows that it stopped", pause, [&] { player.togglePause(); }},
                {"a video that ends at a press of the Play/Pause key shows that it stopped", pause, [&] { media.command(MediaCommand::Toggle); }},
                {"a video that ends when the timeline is released shows that it stopped", [&] { player.beginScrub(); player.scrub(30.5); }, [&] { player.endScrub(); }},
                {"a video that ends after a drag of its timing shows that it stopped", [&] { player.seek(30.5); player.holdFrame(); }, [&] { player.releaseFrame(); }},
            }) {
                if (!plays(cut, 5)) return false;
                stop();
                keepBusy();
                resume();
                if (!stops(name)) return false;
            }

            // The same goes for the player that a crossfade brings in.
            auto *prefs = qmlContext(&root)->contextProperty("prefs").value<QObject *>();
            prefs->setProperty("crossfade", 4);
            player.setAudioPolicy("always");
            auto *first = player.handle();
            if (!plays(file("Songs/1.flac"), 3) || !until("the next song plays in the second player", [&] {
                return player.title == "2.flac" && player.handle() != first && player.audibleHandles().size() == 1;
            })) return false;
            player.togglePause();
            player.seek(player.duration - .02);
            keepBusy();
            player.togglePause();
            if (!stops("a song that ends at the press of the button after a crossfade shows that it stopped")) return false;
            prefs->setProperty("crossfade", 0);
            player.setAudioPolicy("ask");
