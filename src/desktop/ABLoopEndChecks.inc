        {
            // Auto-skip and the end of the file leave a loop alone. Intro.mkv is 32 s with its outro from 20 s.
            auto &loop = player.abLoop;
            const auto policy = player.videoPolicy();
            const auto settle = [&](const char *name, double time) {
                player.seek(time);
                return until(name, [&] {
                    double engineTime = -1;
                    return player.paused && mpv_get_property(player.handle(), "time-pos", MPV_FORMAT_DOUBLE, &engineTime) >= 0 &&
                        std::abs(engineTime - time) < .05;
                });
            };
            const auto repeats = [&](const char *name, auto steady) {
                double last = player.position;
                int returns = 0;
                bool held = true;
                const bool done = until(name, [&] {
                    held = held && steady();
                    if (player.position < last - .5) ++returns;
                    last = player.position;
                    return returns >= 2;
                });
                if (done && !held) qCritical("FAIL %s: playback left the loop", name);
                return done && held;
            };
            player.togglePause();
            if (!settle("paused before the outro", 19.3) || !loopKey() || !loop.pending()) return false;
            segments->setProperty("autoOutro", true);
            player.togglePause();
            if (!until("a waiting loop start keeps auto-skip out of the outro", [&] {
                return !player.paused && player.position > 20.8 && player.position < 23 && segments->active() == 2 && loop.pending();
            })) return false;
            if (!loopKey() || !loop.looping()) return false;
            if (!repeats("a loop over the start of the outro repeats without skipping it", [&] {
                return player.position < loop.end() + .3 && feedbackMessage->property("text") != "Outro skipped";
            })) return false;
            player.togglePause();
            if (!loopKey() || loop.looping()) return false;

            // A loop whose end is the end of the file keeps repeating and never completes the file.
            if (!settle("paused near the end of the outro", 30.6) || !loopKey() ||
                !settle("paused a little later", 31.4) || !loopKey() || !loop.looping()) return false;
            auto *bar = visualChild(timeline, "loopEndMarker");
            const auto grip = bar->mapToScene({bar->width() / 2, bar->height() / 2});
            mouse(grip, QEvent::MouseButtonPress, Qt::LeftButton);
            mouse(grip + QPointF(300, 0), QEvent::MouseMove, Qt::LeftButton);
            mouse(grip + QPointF(300, 0), QEvent::MouseButtonRelease, Qt::NoButton);
            if (!until("dragging the end handle past the end of the file stops at its end", [&] {
                return loop.looping() && loop.end() == player.duration;
            })) return false;
            player.setVideoPolicy("always");
            player.togglePause();
            if (!repeats("a loop to the last frame repeats without completing the file or skipping the outro", [&] {
                int eof = 0;
                mpv_get_property(player.handle(), "eof-reached", MPV_FORMAT_FLAG, &eof);
                return !player.paused && !eof && player.title == "Intro.mkv" && player.nextFile.isEmpty() &&
                    !prompt->property("visible").toBool() && feedbackMessage->property("text") != "Outro skipped" &&
                    player.position >= loop.start() - .3;
            })) return false;
            // Should mpv stop at the end of the file instead of looping, Player returns to the start itself.
            for (const char *name : {"ab-loop-a", "ab-loop-b"}) mpv_set_property_string(player.handle(), name, "no");
            if (!repeats("a loop that mpv lets run to the end of the file still returns to its start", [&] {
                return player.title == "Intro.mkv" && player.nextFile.isEmpty() && !prompt->property("visible").toBool() &&
                    player.position >= loop.start() - .3 && loop.looping();
            })) return false;
            player.togglePause();
            if (!loopKey() || loop.looping()) return false;
            segments->setProperty("autoOutro", false);
            player.setVideoPolicy(policy);
            player.seek(21);
            player.togglePause();
            if (!until("back in the outro after the loop", [&] {
                return !player.paused && player.position > 21 && player.position < 23 && segments->active() == 2;
            })) return false;
        }
