        {
            // Videos at different loudness, measured with the app's own FFmpeg.
            const QDir folder(QFileInfo(originalFile).dir().filePath("Loudness"));
            const QDir sync(QFileInfo(originalFile).dir().filePath("Sync"));
            auto *prefs = qmlContext(&root)->contextProperty("prefs").value<QObject *>();
            auto &loudness = player.loudness;
            const auto path = [&](const char *name) { return folder.filePath(name); };
            const auto filters = [&] {
                char *value = mpv_get_property_string(player.handle(), "af");
                const QByteArray copy(value);
                mpv_free(value);
                return copy;
            };
            // A failure says what the measurement was doing. On GitHub's Windows runner, FFmpeg can print its whole
            // answer and then never end (#405).
            auto &plainUntil = until;
            auto until = [&](const char *name, auto passed, SlideClock *clock = nullptr, int limitMs = 12000) {
                if (plainUntil(name, passed, clock, limitMs)) return true;
                qCritical() << "Measuring" << loudness.measuring() << "after" << loudness.property("runs").toInt() << "starts";
                for (auto *program : loudness.findChildren<MediaProcess *>())
                    qCritical().noquote() << program->program() << program->state() << "exit code" << program->exitCode() << "printed"
                                          << program->readAllStandardOutput().right(500) << program->readAllStandardError().right(500);
                return false;
            };
            const auto target = [&] { return loudness.property("target").toDouble(); };
            const auto applied = [&] { return loudness.property("applied").toDouble(); };
            const auto runs = [&] { return loudness.property("runs").toInt(); };
            const auto measuring = [&] { return loudness.measuring(); };
            const auto stored = [&](const char *name) { return LoudnessScan::stored(path(name)).has_value(); };
            const auto gainOf = [&](const char *name, int stream) {
                const auto levels = LoudnessScan::stored(path(name));
                return levels && levels->contains(stream) ? LoudnessScan::gain(levels->value(stream)) : 999.;
            };
            const auto same = [](double a, double b) { return std::abs(a - b) < .05; };
            const auto play = [&](const QString &file, const char *what) {
                player.openAt(file, 0);
                return until(what, [&] {
                    return player.loaded && player.mediaPath() == QFileInfo(file).canonicalFilePath() && !player.paused && player.position > 0;
                });
            };
            const auto settle = [&](int ms) {
                QElapsedTimer waited;
                waited.start();
                return until("measuring has had its chance to start", [&] { return waited.elapsed() > ms; });
            };
            // Runs an action the moment a measurement of this file starts, before it can finish.
            const auto whenMeasuring = [&](const QString &file, std::function<void()> action) {
                auto connection = std::make_shared<QMetaObject::Connection>();
                *connection = QObject::connect(&loudness, &Loudness::changed, &loudness, [&loudness, file, action, connection] {
                    if (loudness.measuring() != file) return;
                    QObject::disconnect(*connection);
                    action();
                }, Qt::QueuedConnection);
            };
            // Each file whose measurement starts, in order. The next file's turn comes when FFmpeg is done with
            // this one, however long that takes, so a check about one file counts only that file's tries.
            QStringList tried;
            int seenRuns = runs();
            QObject observer;
            QObject::connect(&loudness, &Loudness::changed, &observer, [&] {
                if (runs() == seenRuns) return;
                seenRuns = runs();
                tried.append(measuring());
            });
            QSettings().remove("loudness");
            prefs->setProperty("evenLoudness", false);
            player.setVideoPolicy("never");
            const int before = runs();

            if (!play(path("Episode 1.mkv"), "a video plays with the loudness switch off") || !settle(2600)) return false;
            if (runs() != before || filters().contains("volume@gain") || target() != 0) {
                qCritical("FAIL a video with the switch off is neither measured nor changed");
                return false;
            }
            qInfo("PASS a video with the switch off is neither measured nor changed");

            // The playing video is measured, then the file Next opens, even with Never load next.
            bool between = false;
            prefs->setProperty("evenLoudness", true);
            if (!until("the playing video is measured and moves to its level over about a second", [&] {
                    between |= applied() > .1 && applied() < target() - .1;
                    return target() > 4 && same(target(), gainOf("Episode 1.mkv", 1)) && same(applied(), target());
                }) || !between ||
                !until("the file Next opens is measured under Never load next", [&] { return stored("Episode 2.mkv"); })) return false;
            const double raised = target();
            const int measured = runs();
            player.stepEpisode(1);
            if (!until("Next opens a measured video at its level from the first position", [&] {
                    if (!player.loaded || player.title != "Episode 2.mkv") return false;
                    return same(applied(), gainOf("Episode 2.mkv", 1)) && target() < -10 && filters().contains("volume@gain") &&
                        runs() == measured;
                })) return false;

            // Always load next: the following episode is measured while this one plays, and starts corrected.
            player.setVideoPolicy("always");
            if (!until("the next episode is measured while this one plays", [&] { return stored("Episode 3.mkv") && measuring().isEmpty(); })) return false;
            player.seek(11.5);
            if (!until("an autoplayed episode starts at its level", [&] {
                    if (!player.loaded || player.title != "Episode 3.mkv") return false;
                    return player.position < 2 && same(applied(), gainOf("Episode 3.mkv", 1)) && same(applied(), raised) &&
                        filters().contains("volume@gain");
                }, nullptr, 20000)) return false;

            // Another audio stream uses its own stored level at once.
            const int afterAutoplay = runs();
            int loudTrack = -1;
            for (const auto &track : std::as_const(player.audioTracks))
                if (track.toMap()["title"] == "Loud") loudTrack = track.toMap()["trackId"].toInt();
            player.chooseTrack(true, loudTrack);
            if (!same(applied(), gainOf("Episode 3.mkv", 2)) || !same(target(), applied()) || runs() != afterAutoplay) {
                qCritical() << "FAIL a stored stream's level applies at once" << applied() << gainOf("Episode 3.mkv", 2);
                return false;
            }
            qInfo("PASS a stored stream's level applies at once");

            // A track chosen just before mpv's A-B loop returns gets its own gain in the filters at once,
            // and keeps it through the repeat.
            {
                auto &loop = player.abLoop;
                int quietTrack = -1;
                for (const auto &track : std::as_const(player.audioTracks))
                    if (track.toMap()["title"] == "Quiet") quietTrack = track.toMap()["trackId"].toInt();
                const auto quietGain = "volume=" + QByteArray::number(gainOf("Episode 3.mkv", 1), 'f', 2) + "dB";
                player.seek(1);
                if (!until("an episode plays before a loop with two tracks", [&] { return player.position > 1.2 && player.position < 2; })) return false;
                loop.cycle();
                const double loopStart = loop.start();
                if (!until("the two-track loop's end comes later", [&] { return player.position > loopStart + 3; })) return false;
                loop.cycle();
                if (!until("the two-track loop runs", [&] { return loop.looping() && player.position < loopStart + 1; })) return false;
                if (!until("playback nears the loop's end", [&] { return player.position < loop.end() && loop.end() - player.position < .5; })) return false;
                player.chooseTrack(true, quietTrack);
                const auto atSwitch = filters();
                if (!atSwitch.contains(quietGain) || !same(applied(), gainOf("Episode 3.mkv", 1))) {
                    qCritical() << "FAIL a track chosen just before the loop returns gets its gain in the filters" << applied() << atSwitch;
                    return false;
                }
                if (!until("the loop returns after the track change", [&] { return player.position < loopStart + 1; }) ||
                    !until("the repeat keeps the new track's gain", [&] {
                        return player.position > loopStart + 1.5 && filters().contains(quietGain) && same(applied(), gainOf("Episode 3.mkv", 1));
                    })) return false;
                player.chooseTrack(true, loudTrack);
                loop.cycle();
                if (!until("the two-track loop clears on the loud track", [&] {
                        return !loop.active() && same(applied(), gainOf("Episode 3.mkv", 2));
                    })) return false;
            }

            // Night mode works on the corrected sound, ahead of the limiter. Volume and mute leave the gain alone.
            prefs->setProperty("equalizer", "night");
            if (!until("the gain comes before Night mode's compressor and the limiter", [&] {
                    const auto chain = filters();
                    const auto gain = chain.indexOf("volume@gain"), compressor = chain.indexOf("acompressor");
                    return gain > 0 && compressor > gain && chain.indexOf("alimiter") > compressor && player.soundPlaying(AudioEqualizer::preset("night"));
                })) return false;
            const int volume = player.volume();
            player.setVolume(35);
            player.toggleMute();
            const bool unchanged = same(applied(), gainOf("Episode 3.mkv", 2)) && same(target(), applied());
            player.toggleMute();
            player.setVolume(volume);
            prefs->setProperty("equalizer", "flat");
            if (!unchanged) { qCritical("FAIL volume and mute leave the correction alone"); return false; }
            qInfo("PASS volume and mute leave the correction alone");

            // Off and on again during playback, with a seek in the middle of the ramp.
            const QString playing = player.mediaPath();
            bool sought = false;
            prefs->setProperty("evenLoudness", false);
            if (!until("switching off returns to the uncorrected level without reloading", [&] {
                    if (!sought && applied() < -2 && applied() > gainOf("Episode 3.mkv", 2) + 2) {
                        sought = true;
                        player.seek(1);
                    }
                    return sought && target() == 0 && applied() == 0 && player.mediaPath() == playing && player.position > 1.2;
                })) return false;
            prefs->setProperty("evenLoudness", true);
            if (!until("switching on ramps back to the stored level", [&] {
                    return same(applied(), gainOf("Episode 3.mkv", 2)) && player.mediaPath() == playing;
                })) return false;
            // A seek Player didn't send, as an A–B loop return does, brings back the gain the ramp left in place.
            const auto current = "volume=" + QByteArray::number(applied(), 'f', 2) + "dB";
            const char *rewind[] = {"seek", "1", "absolute", nullptr};
            // The last step writes the filters only when mpv refused it, which leaves nothing to check.
            const auto placed = filters();
            if (placed.contains(current)) qInfo("SKIP the ramp's last step rewrote the filters");
            else if (mpv_command(player.handle(), rewind) < 0 ||
                     !until("a seek from elsewhere restores the gain without replacing the filters", [&] {
                         return player.position > 1.2 && player.position < 2.5 && same(player.playingGain(), applied()) && filters() == placed;
                     })) return false;

            // Silence and a video without audio play uncorrected, with no error, and silence is remembered.
            if (!play(path("Episode 4.mkv"), "a silent video plays") ||
                !until("a silent video is measured as having no level", [&] { return stored("Episode 4.mkv") && target() == 0 && applied() == 0; })) return false;
            // With Never load next, the video without audio stays open however long measuring takes.
            player.setVideoPolicy("never");
            tried.clear();
            if (!play(sync.filePath("Silent.mkv"), "a video without audio plays")) return false;
            const QString unmeasurable = player.mediaPath();
            if (!until("a video without audio is tried once, then the next file has its turn", [&] {
                    return tried.count(unmeasurable) == 1 && measuring().isEmpty();
                }, nullptr, 20000)) return false;
            if (target() != 0 || !player.error.isEmpty()) { qCritical("FAIL a video without audio plays uncorrected"); return false; }
            // A file that can't be measured isn't tried again while it plays.
            if (!settle(2600) || tried.count(unmeasurable) != 1) {
                qCritical() << "FAIL a file that can't be measured isn't tried again while it plays" << tried;
                return false;
            }
            player.setVideoPolicy("always");
            const int silentRuns = runs();
            if (!play(path("Episode 4.mkv"), "the silent video opens again") || !settle(2600) || runs() != silentRuns) {
                qCritical("FAIL a silent video isn't measured twice");
                return false;
            }
            qInfo("PASS silence plays uncorrected and isn't measured twice");

            // Music is never measured or changed.
            const int songRuns = runs();
            if (!play(path("Theme.m4a"), "a song plays with the switch on") || !settle(2600)) return false;
            if (runs() != songRuns || filters().contains("volume@gain") || target() != 0 || !measuring().isEmpty()) {
                qCritical("FAIL music is neither measured nor changed");
                return false;
            }
            qInfo("PASS music is neither measured nor changed");

            // A measured video opens again at its level without a new measurement.
            const int reopenRuns = runs();
            if (!play(path("Episode 1.mkv"), "a measured video opens again") || !same(applied(), raised) || !settle(2600) ||
                runs() != reopenRuns) {
                qCritical() << "FAIL a measured video starts corrected and isn't measured again" << applied() << runs() << reopenRuns;
                return false;
            }
            qInfo("PASS a measured video starts corrected and isn't measured again");

            // mpv's own A-B loop rebuilds the filters without Player, at their written values. A gain
            // that changes while it loops still ramps, and is written before each return to the start.
            auto &loop = player.abLoop;
            player.seek(1);
            if (!until("a video plays before an A-B loop", [&] { return player.position > 1.2 && player.position < 3; })) return false;
            loop.cycle();
            if (!until("the loop's end comes later", [&] { return player.position > 7; })) return false;
            loop.cycle();
            if (!until("the A-B loop runs from its start", [&] { return loop.looping() && player.position < loop.start() + 1; })) return false;
            const auto rampsInLoop = [&](bool on, double to, const char *name) {
                bool between = false, written = false;
                double landedAt = -1;
                prefs->setProperty("evenLoudness", on);
                const bool passed = until(name, [&] {
                    between |= std::abs(applied() - to) > .5 && std::abs(applied() - (raised - to)) > .5;
                    if (landedAt < 0 && same(applied(), to)) landedAt = player.position;
                    // Read the filters just before the return, after the ramp landed in this pass.
                    if (landedAt >= 0 && player.position > landedAt && loop.end() - player.position < .5) {
                        const auto chain = filters();
                        written = to == 0 ? !chain.contains("volume@gain") : chain.contains("volume=" + QByteArray::number(to, 'f', 2) + "dB");
                        return true;
                    }
                    return false;
                });
                if (!passed) return false;
                if (!between || !written) {
                    qCritical() << "FAIL" << name << "ramp" << between << "written before the return" << written << filters();
                    return false;
                }
                return true;
            };
            if (!rampsInLoop(false, 0, "switching off in a loop ramps and is written before the return") ||
                !rampsInLoop(true, raised, "switching on in a loop ramps and is written before the return")) return false;
            loop.cycle();
            if (!until("the A-B loop clears", [&] { return !loop.active(); })) return false;

            // Next never measures music: a song after the video in the folder is left alone.
            player.setVideoPolicy("never");
            const QDir mixed(folder.filePath("Mixed"));
            tried.clear();
            if (!play(mixed.filePath("01.mp4"), "a video plays before a song in the folder") ||
                !until("the video before the song is measured", [&] {
                    return LoudnessScan::stored(mixed.filePath("01.mp4")) && measuring().isEmpty();
                }, nullptr, 20000) || !settle(2600)) return false;
            if (tried != QStringList{player.mediaPath()}) {
                qCritical() << "FAIL Next never measures a song" << tried;
                return false;
            }
            qInfo("PASS Next never measures a song");

            // Ask every time measures the file the prompt offers.
            QSettings().remove("loudness");
            player.setVideoPolicy("ask");
            if (!play(path("Episode 1.mkv"), "a video plays under Ask every time") ||
                !until("the next file is measured under Ask every time", [&] { return stored("Episode 2.mkv"); })) return false;
            player.seek(11.5);
            if (!until("the prompt offers the measured file", [&] { return player.nextFile == "Episode 2.mkv"; }, nullptr, 20000)) return false;
            player.respondToNext(true, false);

            // Opening the file being measured as the next one lets the measurement finish, and its level ramps in.
            player.showHistory();
            QSettings().remove("loudness");
            player.setVideoPolicy("always");
            whenMeasuring(path("Episode 2.mkv"), [&] { player.openAt(path("Episode 2.mkv"), 0); });
            if (!play(path("Episode 1.mkv"), "a video plays before its next one is measured") ||
                !until("opening the file being measured keeps the measurement and ramps to its level", [&] {
                    return player.title == "Episode 2.mkv" && stored("Episode 2.mkv") && target() < -10 && same(applied(), target());
                })) return false;
            // The measurement can also end while mpv still opens the file, which then starts at its level.
            {
                std::unique_ptr<mpv_handle, decltype(&mpv_destroy)> holder(nullptr, mpv_destroy);
                std::uint64_t held = 0;
                QSettings().remove("loudness");
                whenMeasuring(path("Episode 2.mkv"), [&] {
                    holder.reset(mpv_create_client(player.handle(), "loudness"));
                    if (holder && mpv_hook_add(holder.get(), 1, "on_load", 0) >= 0) player.openAt(path("Episode 2.mkv"), 0);
                });
                if (!play(path("Episode 1.mkv"), "a video plays before its next one is measured once more") ||
                    !until("a measurement ends while its file opens", [&] {
                        if (!holder) return false;
                        for (const auto *event = mpv_wait_event(holder.get(), 0); event->event_id != MPV_EVENT_NONE; event = mpv_wait_event(holder.get(), 0))
                            if (event->event_id == MPV_EVENT_HOOK) held = static_cast<mpv_event_hook *>(event->data)->id;
                        return held && !player.loaded && stored("Episode 2.mkv") && measuring().isEmpty();
                    })) return false;
                mpv_hook_continue(holder.get(), held);
                holder.reset();
                if (!until("a file whose measurement ended meanwhile starts at its level", [&] {
                    return player.loaded && player.title == "Episode 2.mkv" && target() < -10 && same(applied(), target());
                })) return false;
            }

            // Opening a file elsewhere stops measuring the next one here.
            QSettings().remove("loudness");
            whenMeasuring(path("Episode 2.mkv"), [&] { player.openAt(sync.filePath("Silent.mkv"), 0); });
            if (!play(path("Episode 1.mkv"), "a video plays before opening another folder") ||
                !until("opening another folder stops measuring the next file here", [&] {
                    return player.title == "Silent.mkv" && measuring().isEmpty();
                }) || !settle(1500)) return false;
            if (stored("Episode 2.mkv")) { qCritical("FAIL opening another folder stores nothing for the next file here"); return false; }

            // Switching off or returning to History stops a measurement.
            QSettings().remove("loudness");
            whenMeasuring(path("Episode 2.mkv"), [&] { prefs->setProperty("evenLoudness", false); });
            if (!play(path("Episode 1.mkv"), "a video plays before switching off mid-measurement") ||
                !until("switching off stops the measurement", [&] { return !loudness.enabled() && measuring().isEmpty(); }) ||
                !settle(1500)) return false;
            if (stored("Episode 2.mkv")) { qCritical("FAIL switching off mid-measurement stores nothing"); return false; }
            prefs->setProperty("evenLoudness", true);
            QSettings().remove("loudness");
            bool left = false;
            whenMeasuring(path("Episode 1.mkv"), [&] { left = true; player.showHistory(); });
            if (!play(path("Episode 1.mkv"), "a video plays before returning to History mid-measurement") ||
                !until("History stops the measurement", [&] { return left && !player.loaded && measuring().isEmpty(); }) ||
                !settle(1500)) return false;
            if (stored("Episode 1.mkv")) { qCritical("FAIL returning to History mid-measurement stores nothing"); return false; }

            // A sleep fade that is already running stays last when the gain first adds the equalizer.
            auto &timer = player.sleep;
            QSettings().remove("loudness");
            if (!play(path("Episode 1.mkv"), "a video plays before a sleep fade")) return false;
            timer.choose(SleepTimer::Minutes15);
            const auto clock = timer.clock;
            timer.clock = [clock] { return clock() + 100 * qint64(60000); };
            timer.update();
            timer.clock = clock;
            if (!until("the gain lands during the sleep fade and the fade stays last", [&] {
                    const auto chain = filters();
                    return same(applied(), raised) && chain.indexOf("@equalizer") >= 0 && chain.indexOf("@sleepfade") > chain.indexOf("@equalizer");
                }) || !until("the sleep fade still pauses", [&] { return !player.loaded && !timer.active(); }, nullptr, 15000)) return false;

            prefs->setProperty("evenLoudness", false);
            player.setVideoPolicy("ask");
            QSettings().remove("loudness");
        }
