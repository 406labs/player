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
