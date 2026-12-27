        {
            // Three short videos and three steady tones of their own, so other checks' fixtures stay as they were.
            const QDir sleepFolder(QFileInfo(originalFile).dir().filePath("Sleep"));
            auto &timer = player.sleep;
            auto *prefs = qmlContext(&root)->contextProperty("prefs").value<QObject *>();
            auto *warning = item("sleepWarning");
            auto *extend = item("sleepExtend");
            auto *cancel = item("sleepCancel");
            if (!warning || !extend || !cancel || !prompt) return false;
            const auto filters = [](mpv_handle *mpv) {
                char *value = mpv_get_property_string(mpv, "af");
                const QByteArray copy(value);
                mpv_free(value);
                return copy;
            };
            const auto fading = [&] { return filters(player.handle()).contains("sleepfade"); };
            // Fades last five seconds of the file, so a check that only waits for one to end runs it at 4×. The speed
            // stays for the next file and can only change while one is open, so that one goes back to 1×.
            const auto usualSpeed = [&] {
                if (player.loaded && player.speed() != 1) player.setSpeed(1);
                return player.speed() == 1;
            };
            const auto play = [&](const QString &name, double from) {
                player.openAt(sleepFolder.filePath(name), from);
                return until("a file for the sleep timer plays", [&] {
                    return player.loaded && usualSpeed() && player.title == QFileInfo(name).fileName() && !player.paused && player.position > from;
                });
            };
            const auto inHistory = [&] {
                return !player.loaded && player.mediaPath().isEmpty() && !timer.active() && player.nextFile.isEmpty() &&
                    !prompt->property("visible").toBool() && !root.property("compact").toBool() && item("historyHome")->isVisible();
            };
            const auto stoppedAt = [&](const char *name, bool atEnd) {
                if (!inHistory()) return false;
                const auto recent = history.groups().value(0).toMap();
                return recent["path"] == sleepFolder.filePath(name) && (!atEnd || recent["watched"].toBool());
            };
            const auto stays = [&](const char *name) {
                if (!scansDone("folder scans finish after the timer stops")) return false;
                if (stoppedAt(name, false)) { qInfo("PASS nothing loads after the timer stops"); return true; }
                qCritical() << "FAIL nothing loads after the timer stops" << player.title;
                return false;
            };
            const auto watched = [&](const char *name) { return PlaybackStore().load(sleepFolder.filePath(name)).watched(); };
            // A minute long enough to look at the warning, with the deadline still a few seconds away.
            const auto warnSoon = [&](int choice) {
                timer.setMinute(1000);
                timer.choose(choice);
                timer.setMinute(60000);
                timer.update();
            };
            // The deadline passes now, in the middle of whatever is under way.
            const auto expireNow = [&] {
                const auto clock = timer.clock;
                timer.clock = [clock] { return clock() + 100 * qint64(60000); };
                timer.update();
                timer.clock = clock;
            };
            const auto inside = [&](QQuickItem *shown) {
                return shown && shown->isVisible() && root.boundingRect().contains(shown->mapRectToScene(shown->boundingRect()));
            };
            const int volume = player.volume();
            player.setVideoPolicy("ask");
            player.setAudioPolicy("ask");
            window.resize(800, 546);
            timer.setMinute(60000);

            if (!play("1.mkv", 10)) return false;
            timer.choose(SleepTimer::Episodes2);
            if (!until("a sleep timer shows its choice", [&] { return card("sleep", "Sleep timer · After 2 episodes"); }) ||
                !until("an episode timer loads the next file without asking", [&] {
                    return player.loaded && player.title == "2.mkv" && !player.paused && player.nextFile.isEmpty() &&
                        !prompt->property("visible").toBool() && timer.remaining() == "1 left";
                }) || !until("the last file fades out at its end", [&] {
                    return fading() && filters(player.handle()).contains("st=7.") && warning->isVisible() && extend->isVisible() &&
                        extend->property("text") == "+1 episode" && item("sleepWarningLabel")->property("text") == "Stopping after this episode";
                })) return false;
            player.seek(10.5);
            if (!until("the last file stops at its end without the prompt", [&] { return stoppedAt("2.mkv", true); }) ||
                !until("the timer says it ended", [&] { return card("sleep", "Sleep timer ended"); }) ||
                !stays("2.mkv")) return false;
            if (!watched("1.mkv") || !watched("2.mkv") || player.videoPolicy() != "ask") {
                qCritical("FAIL both files the timer let play are watched and the setting is unchanged");
                return false;
            }

            if (!play("1.mkv", 1)) return false;
            timer.choose(SleepTimer::Episodes2);
            player.stepEpisode(1);
            if (!until("a file skipped to by hand counts nothing", [&] {
                return player.loaded && player.title == "2.mkv" && timer.remaining() == "2 left";
            })) return false;
            timer.clear();

            if (!play("3.mkv", 10)) return false;
            timer.choose(SleepTimer::Folder);
            if (!until("at the end of the folder the warning offers no more episodes", [&] {
                return warning->isVisible() && !extend->isVisible() && cancel->isVisible() && timer.remaining() == "1 left";
            }) || !until("the end of the folder stops the last file", [&] { return stoppedAt("3.mkv", true); })) return false;

            if (!play("2.mkv", 10)) return false;
            timer.choose(SleepTimer::Episodes3);
            if (!until("three episodes stop early at the last file there is", [&] { return player.title == "3.mkv" && player.loaded && !player.paused; })) return false;
            player.seek(10.5);
            if (!until("the last file in the folder stops", [&] { return stoppedAt("3.mkv", true); })) return false;

            player.setVideoPolicy("history");
            if (!play("1.mkv", 10)) return false;
            timer.choose(SleepTimer::Episodes1);
            if (!until("after this episode returns to History", [&] { return stoppedAt("1.mkv", true); }) || !stays("1.mkv"))
                return false;
            player.setVideoPolicy("ask");

            // One more episode lets the last file play into the next.
            if (!play("1.mkv", 9.5)) return false;
            timer.choose(SleepTimer::Episodes1);
            if (!until("the warning offers one more episode", [&] { return fading() && inside(warning) && extend->isVisible(); })) return false;
            if (!output.isEmpty()) capture().save(output + ".sleep-episode.png");
            click(extend, .5);
            if (!until("+1 episode removes the fade and counts one more", [&] {
                return !fading() && timer.remaining() == "2 left" && !warning->isVisible() && timer.choice() == SleepTimer::Episodes1;
            }) || !until("+1 episode loads the next file without asking", [&] {
                return player.title == "2.mkv" && player.loaded && player.nextFile.isEmpty() && !player.paused;
            })) return false;
            player.seek(10.5);
            if (!until("+1 episode stops at the end of the next file", [&] { return stoppedAt("2.mkv", true); })) return false;

            // The last file's fade follows its own time.
            if (!play("1.mkv", 8)) return false;
            timer.choose(SleepTimer::Episodes1);
            if (!until("the last file starts its fade", [&] { return fading() && player.position > 7.2; })) return false;
            prefs->setProperty("equalizer", "bass");
            if (!until("an equalizer turned on during the fade goes before it", [&] {
                const auto chain = filters(player.handle());
                const auto eq = chain.indexOf("equalizer@band0"), fade = chain.indexOf("sleepfade");
                return eq >= 0 && fade > eq;
            })) return false;
            prefs->setProperty("equalizer", "flat");
            player.seek(3);
            if (!until("seeking back from the fade plays on with the timer", [&] {
                return player.position > 3.5 && player.position < 6 && !player.paused && fading() && timer.active();
            })) return false;
            timer.clear();
            if (!until("clearing the timer removes the fade", [&] { return !fading(); })) return false;

            if (!play("1.mkv", 1)) return false;
            timer.choose(SleepTimer::Minutes30);
            player.showHistory();
            if (!until("History turns the timer off", [&] { return !player.loaded && !timer.active(); }) || !play("1.mkv", 1) || timer.active()) return false;

            // Leave more than five seconds after the fade so the file is resumable.
            timer.setMinute(50);
            if (!play("1.mkv", .5)) return false;
            timer.choose(SleepTimer::Minutes15);
            if (!until("a minute timer fades out when it fires", fading)) return false;
            player.setSpeed(4);
            if (!until("a minute timer returns to History after its fade", [&] { return stoppedAt("1.mkv", false); })) return false;
            {
                const auto saved = PlaybackStore().load(sleepFolder.filePath("1.mkv"));
                const auto recent = history.groups().value(0).toMap();
                if (player.volume() != volume || saved.resumePosition() < 6 || std::abs(saved.position - recent["position"].toDouble()) > .3) {
                    qCritical() << "FAIL a minute timer saves its resume point and keeps the volume" << saved.position << player.volume();
                    return false;
                }
                player.open(recent["path"].toString());
                if (!until("the History entry resumes at the saved position and volume", [&] {
                    return player.loaded && usualSpeed() && !player.paused && !fading() && player.volume() == volume &&
                        player.position >= saved.position && player.position < saved.position + 1;
                })) return false;
            }
            timer.setMinute(20);

            if (!play("1.mkv", 1)) return false;
            player.togglePause();
            timer.choose(SleepTimer::Minutes15);
            if (!until("a timer that fires while paused returns to History without a fade", [&] {
                return stoppedAt("1.mkv", false) && card("sleep", "Sleep timer ended");
            })) return false;

            player.setVideoPolicy("always");
            if (!play("1.mkv", 10)) return false;
            timer.choose(SleepTimer::Minutes15);
            if (!until("a fade that reaches the end of the file stops there", [&] { return stoppedAt("1.mkv", true); }) || !stays("1.mkv")) return false;

            // A loop that Player itself returns at the end of the file still stops when a minute timer expires.
            {
                auto &loop = player.abLoop;
                timer.setMinute(60000);
                const auto settled = [&](const char *name, double time) {
                    player.seek(time);
                    return until(name, [&] {
                        double engineTime = -1;
                        return player.paused && mpv_get_property(player.handle(), "time-pos", MPV_FORMAT_DOUBLE, &engineTime) >= 0 &&
                            std::abs(engineTime - time) < .05;
                    });
                };
                if (!play("1.mkv", 9)) return false;
                player.togglePause();
                if (!settled("paused at the loop start before the end of the file", 11)) return false;
                loop.cycle();
                if (!loop.pending() || !settled("paused just before the end of the file", 11.5)) return false;
                player.togglePause();
                if (!until("the waiting loop start holds the file at its end", [&] {
                    int eof = 0;
                    mpv_get_property(player.handle(), "eof-reached", MPV_FORMAT_FLAG, &eof);
                    return eof && player.paused && loop.pending();
                })) return false;
                loop.cycle();
                if (!loop.looping()) return false;
                // Player's own return, as when mpv stops at the end of the file instead of looping.
                for (const char *name : {"ab-loop-a", "ab-loop-b"}) mpv_set_property_string(player.handle(), name, "no");
                timer.choose(SleepTimer::Minutes15);
                player.togglePause();
                {
                    double last = player.position;
                    bool reachedEnd = false;
                    if (!until("Player returns the loop to its start at the end of the file", [&] {
                        reachedEnd = reachedEnd || player.position > loop.end() - .4;
                        const bool returned = reachedEnd && player.position < last - .5;
                        last = player.position;
                        return returned && loop.looping() && !player.paused;
                    })) return false;
                }
                expireNow();
                if (!until("an expired minute timer stops a loop that Player returns at the end of the file", [&] {
                    return stoppedAt("1.mkv", false);
                }) || !stays("1.mkv")) return false;
            }

            // Nothing that was under way when the timer stopped starts playback again.
            timer.setMinute(60000);
            if (!play("1.mkv", 10)) return false;
            timer.choose(SleepTimer::Episodes1);
            if (!until("after this episode stops under Always load next", [&] { return stoppedAt("1.mkv", true); })) return false;
            if (!stays("1.mkv")) return false;

            // The deadline passes once the file has ended, while the folder scan for the next one is under way.
            bool ended = false;
            auto atEnd = QObject::connect(&player, &Playback::changed, [&] {
                if (ended || !timer.active() || !player.loaded || player.title != "1.mkv" || !player.paused || player.position != player.duration)
                    return;
                ended = true;
                expireNow();
            });
            if (!play("1.mkv", 10)) return false;
            timer.choose(SleepTimer::Minutes30);
            const bool scanStopped = until("a deadline during the end of file scan stops there", [&] { return ended && stoppedAt("1.mkv", true); }) && stays("1.mkv");
            QObject::disconnect(atEnd);
            if (!scanStopped) return false;

            // The deadline passes while autoplay is loading the next file, at the folder scan's own pace.
            bool loading = false;
            auto atLoad = QObject::connect(&player, &Playback::changed, [&] {
                if (loading || !timer.active() || player.loaded || player.title != "2.mkv") return;
                loading = true;
                expireNow();
            });
            if (!play("1.mkv", 10)) return false;
            timer.choose(SleepTimer::Minutes30);
            const bool loadStopped = until("a deadline during autoplay leaves the finished file first in History", [&] {
                return loading && stoppedAt("1.mkv", true);
            }) && stays("1.mkv");
            QObject::disconnect(atLoad);
            if (!loadStopped) return false;
            player.setVideoPolicy("ask");

            // Releasing a drag after the deadline must not restart playback.
            if (!play("1.mkv", 1)) return false;
            timer.choose(SleepTimer::Minutes30);
            player.beginScrub();
            player.scrub(3);
            expireNow();
            player.endScrub();
            if (!stays("1.mkv") || !play("1.mkv", 1)) return false;
            timer.choose(SleepTimer::Minutes30);
            player.holdFrame();
            expireNow();
            player.releaseFrame();
            if (!stays("1.mkv")) return false;
            timer.setMinute(20);

            if (!play("1.mkv", .5)) return false;
            timer.choose(SleepTimer::Minutes15);
            if (!until("the fade starts before Space", fading)) return false;
            keyPress(Qt::Key_Space);
            if (!until("Space during the fade returns to History", [&] { return stoppedAt("1.mkv", false); })) return false;

            // A scrub during a minute timer's fade moves the fade to where it lands, later or earlier.
            {
                timer.setMinute(60000);
                player.openAt(QFileInfo(originalFile).dir().filePath("Sync/Long.mkv"), 20);
                if (!until("a long file plays for a scrub during the fade", [&] {
                    return player.loaded && player.title == "Long.mkv" && !player.paused && player.position > 20;
                })) return false;
                const auto fadeStart = [&] {
                    const auto chain = filters(player.handle());
                    const int label = chain.indexOf("sleepfade");
                    const int at = label < 0 ? -1 : chain.indexOf("st=", label);
                    return at < 0 ? -1. : chain.mid(at + 3, chain.indexOf(':', at) - at - 3).toDouble();
                };
                timer.choose(SleepTimer::Minutes15);
                expireNow();
                if (!until("the minute timer's fade starts where playback is", [&] {
                    return fading() && std::abs(fadeStart() - player.position) < 1;
                })) return false;
                for (const double target : {32., 10.}) {
                    player.beginScrub();
                    player.scrub(target);
                    player.endScrub();
                    if (!until(target > 20 ? "a scrub forward during the fade moves the fade there" : "a scrub back during the fade moves the fade there", [&] {
                        return player.loaded && fading() && std::abs(fadeStart() - target) < .5 && std::abs(player.position - target) < 1.5;
                    })) {
                        qCritical() << "FAIL the fade starts at" << fadeStart() << "after a scrub to" << target;
                        return false;
                    }
                }
                player.setSpeed(4);
                if (!until("the moved fade still returns to History", [&] { return !player.loaded && !timer.active(); })) return false;
            }

            // The warning, and what its buttons do, on a file long enough to show it everywhere.
            timer.setMinute(60000);
            player.openAt(QFileInfo(originalFile).dir().filePath("Sync/Long.mkv"), 1);
            if (!until("a long file plays for the warning", [&] { return player.loaded && usualSpeed() && player.title == "Long.mkv" && !player.paused; })) return false;
            warnSoon(SleepTimer::Minutes15);
            if (!until("a minute before, the warning offers 15 more minutes", [&] {
                return inside(warning) && extend->property("text") == "+15 min" && item("sleepWarningLabel")->property("text") == "Stopping in 1 min";
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".sleep-warning.png");
            click(extend, .5);
            if (!until("+15 min adds a quarter of an hour", [&] {
                return timer.remaining() == "16 min left" && !warning->isVisible() && !player.paused;
            }) || !keyPress(Qt::Key_Space) || !until("Space still pauses after +15 min", [&] { return player.paused; })) return false;
            player.togglePause();
            warnSoon(SleepTimer::Minutes15);
            if (!until("the warning is back", [&] { return warning->isVisible(); })) return false;
            click(cancel, .5);
            if (!until("Cancel timer turns it off and playback goes on", [&] {
                return !timer.active() && !warning->isVisible() && !player.paused && card("sleep", "Sleep timer off");
            })) return false;

            warnSoon(SleepTimer::Minutes15);
            QMetaObject::invokeMethod(&root, "openSettings");
            if (!until("Settings hides the warning", [&] { return root.property("settingsOpen").toBool() && !warning->isVisible(); })) return false;
            QMetaObject::invokeMethod(&root, "closeSettings");
            if (!until("the warning comes back after Settings", [&] { return !root.property("settingsOpen").toBool() && warning->isVisible(); })) return false;
            QMetaObject::invokeMethod(&root, "toggleFullscreen");
            if (!until("the warning shows in fullscreen above the controls", [&] {
                return root.property("fullscreen").toBool() && inside(warning) &&
                    warning->mapRectToScene(warning->boundingRect()).bottom() <= rail->mapToScene({0, 0}).y();
            })) return false;
            QMetaObject::invokeMethod(&root, "toggleFullscreen");
            click(pip, .5);
            if (!until("the warning shows in picture in picture", [&] { return root.property("pip").toBool() && inside(warning); })) return false;
            window.resize(240, 135);
            if (!until("at the smallest picture in picture the pills stay inside the window", [&] {
                return window.width() <= 260 && warning->property("stacked").toBool() && inside(warning) && inside(extend) &&
                    inside(cancel) && inside(item("sleepWarningLabel"));
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".sleep-pip.png");
            window.resize(400, 225);
            rightClickViewport();
            if (!until("the right-click menu with the sleep row still fits picture in picture", [&] {
                auto *bg = menu->property("background").value<QQuickItem *>();
                return menu->property("opened").toBool() && bg && root.boundingRect().contains(bg->mapRectToScene(bg->boundingRect())) &&
                    item("menuSleep") && item("menuSleep")->isEnabled();
            })) return false;
            QMetaObject::invokeMethod(menu, "close");
            player.togglePause();
            expireNow();
            if (!until("timer expiry restores History from picture in picture", inHistory)) return false;

            // The menu that the picture's right click opens.
            window.resize(800, 546);
            // With the sleep row, the whole menu still fits the default window for video, audio, and both.
            for (const char *name : {"Sync/Silent.mkv", "Sleep/Tones/1.flac", "Sync/Long.mkv"}) {
                player.openAt(QFileInfo(originalFile).dir().filePath(name), 1);
                if (!until("a file loads for the menu", [&] { return player.loaded && player.title == QFileInfo(name).fileName() && player.position > 1.2; }))
                    return false;
                rightClickViewport();
                if (!until("the playback menu fits the window without scrolling", [&] {
                    return menu->property("opened").toBool() && menu->property("implicitHeight").toReal() <= menu->property("height").toReal();
                })) return false;
                QMetaObject::invokeMethod(menu, "close");
                if (!until("the playback menu closes", [&] { return !menu->property("visible").toBool(); })) return false;
            }
            rightClickViewport();
            auto *sleepRow = item("menuSleep");
            if (!until("the playback menu has a sleep timer row", [&] { return menu->property("opened").toBool() && sleepRow && sleepRow->isVisible(); }))
                return false;
            openSubmenu(sleepRow);
            if (!until("the sleep submenu lists every option with Off checked", [&] {
                for (int i = 0; i < 10; ++i) {
                    auto *row = visualChild(content, qPrintable(QString("menuSleep_%1").arg(i)));
                    if (!row || !row->isVisible() || row->property("text") != timer.options()[i]) return false;
                }
                return visualChild(content, "menuSleep_0")->property("checked").toBool() && timer.options()[6] == "After this episode";
            })) return false;
            click(visualChild(content, "menuSleep_2"), .5);
            if (!until("choosing 30 min from the menu sets it", [&] {
                return !menu->property("visible").toBool() && timer.choice() == SleepTimer::Minutes30 && card("sleep", "Sleep timer · 30 min");
            })) return false;
            rightClickViewport();
            if (!until("the sleep row shows what is left", [&] {
                return menu->property("opened").toBool() && sleepRow->property("text") == "Sleep timer · 30 min left";
            })) return false;
            openSubmenu(sleepRow);
            if (!until("the chosen option is checked and shows what is left", [&] {
                auto *chosen = visualChild(content, "menuSleep_2");
                return chosen && chosen->isVisible() && chosen->property("checked").toBool() && chosen->property("text") == "30 min · 30 min left" &&
                    !visualChild(content, "menuSleep_0")->property("checked").toBool();
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".sleep-menu.png");
            click(visualChild(content, "menuSleep_0"), .5);
            if (!until("Off turns the timer off", [&] { return !timer.active() && card("sleep", "Sleep timer off"); })) return false;

            // Skip Outro and the warning share the corner without overlapping.
            player.openAt(QFileInfo(originalFile).dir().filePath("Season 2/Intro.mkv"), 21);
            if (!until("Skip Outro shows", [&] { return player.loaded && item("skipSegment")->isVisible(); })) return false;
            warnSoon(SleepTimer::Minutes15);
            if (!until("the warning sits above Skip Outro", [&] {
                const auto skip = item("skipSegment")->mapRectToScene(item("skipSegment")->boundingRect());
                const auto shown = warning->mapRectToScene(warning->boundingRect());
                return inside(warning) && !shown.intersects(skip) && shown.bottom() <= skip.top();
            })) return false;
            timer.clear();

            // Tracks keep blending while the timer counts them, but the last one never does.
            prefs->setProperty("crossfade", 6);
            if (!play("Tones/1.flac", 8)) return false;
            timer.choose(SleepTimer::Episodes2);
            if (!until("an episode timer blends into the next track", [&] {
                return player.title == "2.flac" && player.audibleHandles().size() == 2 && player.nextFile.isEmpty();
            })) return false;
            player.seek(11);
            if (!until("the last track neither blends nor loads the next", [&] { return stoppedAt("Tones/2.flac", true); }) || !stays("Tones/2.flac")) return false;
            if (!watched("Tones/1.flac") || player.audioPolicy() != "ask") { qCritical("FAIL a blended track counts as watched"); return false; }

            player.setAudioPolicy("always");
            timer.setMinute(20);
            if (!play("Tones/1.flac", 8) || !until("two tracks blend", [&] { return player.audibleHandles().size() == 2; })) return false;
            timer.choose(SleepTimer::Minutes15);
            if (!until("a timer firing during a blend fades both tracks", [&] {
                const auto heard = player.audibleHandles();
                return heard.size() == 2 && std::all_of(heard.begin(), heard.end(), [&](mpv_handle *mpv) { return filters(mpv).contains("sleepfade"); });
            })) return false;
            player.setSpeed(4);
            if (!until("both tracks stop and History opens", [&] { return stoppedAt("Tones/2.flac", false); })) return false;

            // With Always load next and crossfade, the timer's last track still plays alone to its end.
            timer.setMinute(60000);
            if (!play("Tones/1.flac", 10)) return false;
            timer.choose(SleepTimer::Episodes1);
            size_t heard = 0;
            if (!until("the last track never blends, even with Always load next", [&] {
                heard = qMax(heard, size_t(player.audibleHandles().size()));
                return stoppedAt("Tones/1.flac", true);
            }) || heard != 1) {
                qCritical() << "FAIL the last track played alone" << heard;
                return false;
            }

            prefs->setProperty("crossfade", 0);
            player.setAudioPolicy("ask");

            // A minute fade that is interrupted leaves nothing behind.
            timer.setMinute(20);
            if (!play("Tones/1.flac", .5)) return false;
            timer.choose(SleepTimer::Minutes15);
            if (!until("a minute fade starts before Next", fading)) return false;
            player.stepEpisode(1);
            if (!until("Next during the fade plays the next track at full level", [&] {
                return player.title == "2.flac" && player.loaded && !player.paused && !fading() && !timer.active();
            })) return false;
            timer.choose(SleepTimer::Minutes15);
            if (!until("a minute fade starts before a seek", fading)) return false;
            const double before = player.position;
            player.seek(.2);
            if (!until("a seek during the fade starts it over from there", [&] {
                return fading() && filters(player.handle()).contains("st=0.2") && player.position < before && !player.paused;
            })) return false;
            player.setSpeed(4);
            if (!until("the restarted fade returns to History", [&] { return stoppedAt("Tones/2.flac", false); })) return false;
            if (!play("Tones/2.flac", 1)) return false;
            timer.choose(SleepTimer::Minutes15);
            if (!until("a minute fade starts before Cancel", fading)) return false;
            timer.cancel();
            {
                const double at = player.position;
                player.setSpeed(4);
                if (!until("cancelling during the fade keeps playing at full level", [&] {
                    return !fading() && !player.paused && player.position > at + 5;
                })) return false;
                if (!usualSpeed()) return false;
            }

            // The mini player shows the notice and a compact warning.
            timer.setMinute(60000);
            if (!play("Tones/3.flac", 1)) return false;
            click(pip, .5);
            if (!until("the mini player opens for the timer", [&] { return root.property("miniPlayer").toBool() && window.size() == QSize(360, 112); })) return false;
            timer.choose(SleepTimer::Minutes30);
            if (!until("the mini player shows the timer in place of the time", [&] {
                return item("miniTime")->property("text") == "30 min" && !feedback->isVisible();
            })) return false;
            warnSoon(SleepTimer::Minutes15);
            auto *miniExtend = item("miniSleepExtend");
            auto *miniCancel = item("miniSleepCancel");
            if (!until("the mini player counts down with both buttons beside the transport", [&] {
                const auto transport = item("miniNext")->mapRectToScene(item("miniNext")->boundingRect());
                return inside(miniExtend) && inside(miniCancel) && !item("miniTime")->isVisible() &&
                    item("miniSleepCountdown")->property("text").toString().startsWith("0:1") &&
                    miniExtend->mapRectToScene(miniExtend->boundingRect()).left() > transport.right();
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".sleep-mini.png");
            click(miniExtend, .5);
            if (!until("+15 in the mini player extends the timer", [&] { return timer.remaining() == "16 min left" && item("miniTime")->isVisible(); })) return false;
            warnSoon(SleepTimer::Minutes15);
            if (!until("the mini warning is back", [&] { return miniCancel->isVisible(); })) return false;
            click(miniCancel, .5);
            if (!until("the mini player cancels the timer", [&] { return !timer.active() && !player.paused; })) return false;
            timer.choose(SleepTimer::Episodes1);
            player.seek(12.5);
            if (!until("timer expiry restores History from the mini player", [&] { return stoppedAt("Tones/3.flac", true); })) return false;
            if (player.videoPolicy() != "ask" || player.audioPolicy() != "ask" || player.volume() != volume) {
                qCritical("FAIL the sleep timer changes no setting");
                return false;
            }
            qInfo("PASS the sleep timer changes no setting");
            // mpv first estimates these files at well under their 30 seconds. The last fade waits for the real end.
            for (const char *name : {"Estimated/Jingle.mp3", "Estimated/Jingle.aac"}) {
                if (!play(name, 15)) return false;
                timer.choose(SleepTimer::Episodes1);
                double start = -1;
                if (!until("the last file's fade is placed", [&] {
                    const auto match = QRegularExpression("sleepfade:[^\\]]*st=([0-9.]+)").match(QString::fromUtf8(filters(player.handle())));
                    if (match.hasMatch()) start = match.captured(1).toDouble();
                    return start >= 0;
                })) return false;
                if (start < 24.5) {
                    qCritical() << "FAIL the sleep fade follows the estimated length" << name << start << player.duration;
                    return false;
                }
                qInfo() << "PASS the sleep fade covers the real end of" << name << start;
                timer.choose(SleepTimer::Off);
                if (!until("the timer is off after the estimated length check", [&] { return !timer.active() && !fading(); })) return false;
                player.togglePause();
            }
        }
