        {
            // A silent video with a picture every 0.5 s up to 20 s, then one every 8 s. The last one, at 56 s, stays for 4 s.
            // mpv's time goes from picture to picture, so the first one after a jump can be far from where it was sent.
            const auto path = QFileInfo(QFileInfo(originalFile).dir().filePath("Sparse/Pictures.mp4")).canonicalFilePath();
            const auto policy = player.videoPolicy();
            const auto engineTime = [&] {
                double time = -1;
                mpv_get_property(player.handle(), "time-pos", MPV_FORMAT_DOUBLE, &time);
                return time;
            };
            const auto landed = [&] {
                int seeking = 1;
                return mpv_get_property(player.handle(), "seeking", MPV_FORMAT_FLAG, &seeking) >= 0 && !seeking;
            };
            const auto follows = [&] { return std::abs(player.position - engineTime()) < .01; };
            // Player gives up on a jump after 3 s. The time has to go on well before that.
            constexpr int soon = 2000;
            // Every time shown on the way has to be in this range.
            const auto within = [&](const char *name, double from, double to, auto passed, int limit) {
                double outside = -1;
                const bool done = until(name, [&] {
                    if (player.position < from - .01 || player.position > to + .01) outside = player.position;
                    return outside >= 0 || passed();
                }, nullptr, limit);
                if (outside >= 0) qCritical("FAIL %s: the time was %.3f, outside %.3f-%.3f", name, outside, from, to);
                return done && outside < 0;
            };
            // Presses on the timeline and waits until mpv shows the picture there. A real click takes longer than that.
            double target = -1;
            const auto press = [&](double time) {
                pointer(timeline, time / player.duration, QEvent::MouseButtonPress);
                target = player.position;
                if (std::abs(target - time) > 1.5) { qCritical("FAIL a press at %.1f goes to %.3f", time, target); return false; }
                QElapsedTimer shown;
                return until("a jump lands while the button is down", [&] {
                    if (!landed() || engineTime() == target) shown.invalidate();
                    else if (!shown.isValid()) shown.start();
                    return timeline->property("pressed").toBool() && player.position == target && shown.isValid() && shown.elapsed() > 60;
                });
            };
            const auto release = [&](double time) { pointer(timeline, time / player.duration, QEvent::MouseButtonRelease); };

            player.setVideoPolicy("never");
            player.openAt(path, 5);
            if (!until("a video with few pictures plays", [&] {
                return player.loaded && player.mediaPath() == path && !player.paused && player.position > 5 && player.duration > 59.9 && landed();
            })) return false;
            for (const double time : {10.2, 16.2, 12.2}) {
                if (!press(time)) return false;
                const double first = engineTime();
                release(time);
                if (!within("the time goes on right after a click with few pictures", target, target + 3, [&] {
                    return !player.paused && player.position > first + .1 && follows();
                }, soon)) return false;
            }
            if (!press(26)) return false;
            release(26);
            if (!within("a click between two distant pictures shows the time of the next one", target, 32, [&] {
                return !player.paused && player.position > 31.9 && follows();
            }, soon)) return false;
            player.seek(12.2);
            if (!within("a jump back never returns to where it came from", 12.2, 15, [&] { return player.position > 12.9 && follows(); }, soon)) return false;
            player.seek(34);
            if (!within("a jump between two distant pictures shows the time of the next one", 34, 40, [&] {
                return player.position > 39.9 && follows();
            }, soon)) return false;
            // A drag that ends where it last stopped.
            if (!press(30)) return false;
            mouse(timeline->mapToScene({timeline->width() * 45 / 60, timeline->height() / 2}), QEvent::MouseMove, Qt::LeftButton);
            mouse(timeline->mapToScene({timeline->width() * 14.2 / 60, timeline->height() / 2}), QEvent::MouseMove, Qt::LeftButton);
            target = player.position;
            QElapsedTimer still;
            still.start();
            if (!within("a drag keeps the time it was dragged to", target, target, [&] {
                return still.elapsed() > 300 && landed() && std::abs(engineTime() - target) < .6;
            }, 12000)) return false;
            release(14.2);
            if (!within("the time goes on right after a drag", target, target + 3, [&] {
                return !player.paused && player.position > target + .6 && follows();
            }, soon)) return false;

            // The next jump goes out while mpv's answer to the one before is on its way, at a different moment each time.
            for (int i = 0; i < 12; ++i) {
                player.seek(26);
                if (i % 2) {
                    for (const QDeadlineTimer limit(2000); !landed() && !limit.hasExpired();) processSmokeEvents();
                    QThread::msleep(i);
                    if (i % 4 == 1) processSmokeEvents();
                    QThread::msleep(20);
                } else for (const QDeadlineTimer limit(i * 6); !limit.hasExpired();) processSmokeEvents();
                const double next = 10.2 + i % 3;
                player.seek(next);
                if (!within("an earlier jump's answer doesn't count for the next one", next, next + 3, [&] {
                    return player.position > next + .6 && follows();
                }, soon)) return false;
            }

            // A loop returns by itself, and a click inside it, away from the handles at its ends, keeps it.
            auto &loop = player.abLoop;
            player.togglePause();
            for (const double time : {4., 14.}) {
                player.seek(time);
                if (!until("paused at an end of the loop", [&] { return player.paused && landed() && engineTime() == time && follows(); })) return false;
                loop.cycle();
            }
            if (!loop.looping()) { qCritical("FAIL a loop in a video with few pictures"); return false; }
            player.togglePause();
            const auto returns = [&](const char *name) {
                player.seek(12.7);
                return within(name, 4, 14.5, [&] { return player.position > 4.4 && player.position < 6 && follows(); }, 12000);
            };
            if (!returns("a loop returns with few pictures") || !press(9.2)) return false;
            const double first = engineTime();
            release(9.2);
            if (!within("the time goes on right after a click inside a loop", target, target + 3, [&] {
                return !player.paused && player.position > first + .1 && follows();
            }, soon) || !loop.looping() || !returns("the loop goes on after the click")) return false;
            player.seek(13.2);
            loop.leave();
            if (!until("playback leaves the loop", [&] { return !loop.active() && !player.paused && player.position > 14.6; })) return false;

            // Close to the end the next picture is far away, or there is none. The video still finishes, and the time never
            // goes back to a picture from before the click.
            const auto finished = [&] { return player.paused && player.position == player.duration && PlaybackStore().load(path).watched(); };
            if (!press(50)) return false;
            release(50);
            if (!within("a click before the last picture shows its time", target, 56, [&] { return player.position > 55.9 && follows(); }, soon) ||
                !within("a video finishes after a click before its last picture", 56, player.duration, finished, 12000)) return false;
            for (const bool click : {true, false}) {
                player.seek(10);
                if (player.paused) player.togglePause();
                if (!until("the video plays again", [&] { return !player.paused && player.position > 10.4; })) return false;
                if (click) {
                    if (!press(58)) return false;
                    release(58);
                } else player.seek(target = 58);
                QElapsedTimer since;
                since.start();
                if (!within("a jump past the last picture doesn't go back to it", target, player.duration, [&] { return since.elapsed() > 1500; }, soon) ||
                    !until("a video finishes after a jump past its last picture", finished)) return false;
            }
            player.setVideoPolicy(policy);
        }
