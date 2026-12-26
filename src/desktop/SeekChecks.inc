        {
            const auto engineAt = [&](double expected, bool held) {
                int paused = 0;
                double time = 0;
                return mpv_get_property(player.handle(), "pause", MPV_FORMAT_FLAG, &paused) >= 0 &&
                    bool(paused) == held &&
                    mpv_get_property(player.handle(), "time-pos", MPV_FORMAT_DOUBLE, &time) >= 0 &&
                    std::abs(time - expected) < .2;
            };
            const auto dragTo = [&](double fraction) {
                mouse(timeline->mapToScene({timeline->width()*fraction, timeline->height()/2}),
                      QEvent::MouseMove, Qt::LeftButton);
            };
            pointer(timeline, .2, QEvent::MouseButtonPress);
            dragTo(.65);
            dragTo(.45);
            QElapsedTimer held;
            held.start();
            if (!until("held scrub previews latest target silently and pauses mpv", [&] {
                return held.elapsed() >= 450 && timeline->property("pressed").toBool() &&
                    player.paused && std::abs(player.position - 5.4) < .2 &&
                    engineAt(5.4, true) && !feedback->isVisible();
            })) return false;
            dragTo(.8);
            dragTo(.5);
            // Playback resumes at once. Nearly stop mpv's clock, so a late look still finds it where it was released.
            const auto pace = [&](double rate) {
                return mpv_set_property(player.handle(), "speed", MPV_FORMAT_DOUBLE, &rate) >= 0;
            };
            if (!pace(.01)) return false;
            pointer(timeline, .5, QEvent::MouseButtonRelease);
            if (!until("release commits final drag direction and resumes", [&] {
                return !player.paused && engineAt(6., false) && card("skipBack", "0:06 / 0:12", true);
            })) return false;
            if (!pace(1) || !until("playback goes on from where the drag ended", [&] {
                return !player.paused && player.position > 6.3;
            })) return false;
            // mpv waits for a picture from this thread. A seek or a pause that waited for mpv would stop the window with it.
            int slow = 0;
            for (int i = 0; i < 10; ++i) {
                player.seek(9);
                QThread::msleep(200);
                QElapsedTimer taken;
                taken.start();
                player.seek(3);
                player.togglePause();
                player.togglePause();
                slow += taken.elapsed() > 100;
                if (!until("playback goes on after quick seeks and pauses", [&] {
                    return !player.paused && player.position > 3.2 && player.position < 4;
                })) return false;
            }
            // A busy computer can delay any one of them.
            if (slow > 1) { qWarning("FAIL seeks and pauses don't stop the window: %d of 10 did", slow); return false; }
            qInfo("PASS seeks and pauses don't stop the window");
            player.seek(9);
            player.togglePause();
            player.seek(2);
            player.togglePause();
            player.seek(7);
            player.togglePause();
            player.seek(4);
            if (!until("the last of several quick seeks and pauses wins", [&] {
                return player.paused && engineAt(4., true) && std::abs(player.position - 4.) < .05;
            })) return false;
            player.togglePause();
            if (!until("playback resumes from the last seek", [&] { return !player.paused && player.position > 4.2; })) return false;
            {
                // Each save waits for the disk, so a pause gets one, with the time mpv stopped at.
                int saves = 0;
                const auto counting = QObject::connect(&player, &Playback::progressSaved, &player, [&] { ++saves; });
                player.togglePause();
                QElapsedTimer since;
                since.start();
                if (!until("a pause is saved where playback stopped", [&] {
                    double time = -1;
                    return since.elapsed() > 300 && mpv_get_property(player.handle(), "time-pos", MPV_FORMAT_DOUBLE, &time) >= 0 &&
                        std::abs(PlaybackStore().load(originalFile).position - time) < .001;
                })) return false;
                QObject::disconnect(counting);
                if (saves != 1) { qWarning("FAIL a pause is saved once: %d times", saves); return false; }
                qInfo("PASS a pause is saved once");
                player.togglePause();
            }
            player.togglePause();
            player.seek(1);
            player.skip(5);
            player.skip(5);
            if (!until("rapid paused skips accumulate from 1 to 11", [&] {
                return player.paused && engineAt(11., true) && std::abs(player.position - 11.) < .2 &&
                    card("skipForward", "0:11 / 0:12", true);
            })) return false;
            player.skip(-10);
            player.skip(-10);
            player.skip(-10);
            if (!until("backward skips keep their direction at zero", [&] {
                return engineAt(0., true) && card("skipBack", "0:00 / 0:12", true);
            })) return false;
            pointer(timeline, .6, QEvent::MouseButtonPress);
            dragTo(.1);
            pointer(timeline, .1, QEvent::MouseButtonRelease);
            if (!until("paused scrub commits without playing", [&] {
                return player.paused && engineAt(1.1, true) && card("skipBack", "0:01 / 0:12", true);
            })) return false;
            if (!keyPress(Qt::Key_Right, Qt::KeypadModifier) || !until("Right skips ten seconds after dragging", [&] {
                return engineAt(11.1, true) && card("skipForward", "0:11 / 0:12", true);
            })) return false;
            if (!keyPress(Qt::Key_Left) || !until("Left skips ten seconds", [&] {
                return engineAt(1.1, true) && card("skipBack", "0:01 / 0:12", true);
            })) return false;
            if (!keyPress(Qt::Key_Right, Qt::ShiftModifier) || !until("Shift+Right skips five seconds", [&] {
                return engineAt(6.1, true);
            })) return false;
            if (!keyPress(Qt::Key_Left, Qt::ShiftModifier) || !until("Shift+Left skips five seconds", [&] {
                return engineAt(1.1, true);
            })) return false;
            if (!keyPress(Qt::Key_Space)) return false;
            pointer(video, .7, QEvent::MouseMove);
            if (!until("playing again after paused scrub", [&] { return !player.paused && player.position > 1.3; }))
                return false;
        }
