        {
            auto *navigation = player.findChild<Navigation *>();
            auto *panel = root.findChild<QObject *>("navigation");
            if (!navigation || !panel) { qCritical("Missing navigation controls"); return false; }
            if (!until("chapter list names the current section", [&] {
                return navigation->chapterAt(player.position) == 1 &&
                    navigation->chapterTitle(player.position) == "Middle";
            })) return false;
            navigation->chapter(1);
            if (!until("next chapter names destination", [&] {
                return std::abs(player.position - 8.) < .1 && feedback->property("detail") == "End";
            })) return false;
            navigation->chapter(-1);
            if (!until("previous chapter seeks back", [&] {
                return std::abs(player.position - 4.) < .1 && feedback->property("detail") == "Middle";
            })) return false;
            if (!QMetaObject::invokeMethod(panel, "show") || !until("navigation popup", [&] {
                return panel->property("visible").toBool() && item("navigationTime") && item("navigationSubmit");
            })) return false;
            item("navigationTime")->setProperty("text", "0:99");
            click(item("navigationSubmit"), .5);
            if (!until("invalid jump keeps the form open", [&] {
                return panel->property("visible").toBool() && navigation->parseTime("0::1") < 0 &&
                    navigation->parseTime("1.5:20") < 0 && navigation->parseTime("13") < 0;
            })) return false;
            item("navigationTime")->setProperty("text", "0:00:02.5");
            click(item("navigationSubmit"), .5);
            if (!until("jump accepts fractional seconds and stays paused", [&] {
                double time = 0;
                int seeking = 1;
                return !panel->property("visible").toBool() && player.paused &&
                    mpv_get_property(player.handle(), "seeking", MPV_FORMAT_FLAG, &seeking) >= 0 && !seeking &&
                    mpv_get_property(player.handle(), "time-pos", MPV_FORMAT_DOUBLE, &time) >= 0 && std::abs(time - 2.5) < .05;
            })) return false;
            const double origin = player.position;
            const int firstFrame = frameCode(video);
            if (!keyPress(Qt::Key_Period) || !until("period advances one frame with feedback", [&] {
                return player.paused && std::abs(player.position - origin - 1./24) < .002 &&
                    card("next", "Next frame") && frameCode(video) == (firstFrame + 1) % 32;
            })) return false;
            if (!keyPress(Qt::Key_Comma) || !until("comma returns to the original frame with feedback", [&] {
                return player.paused && std::abs(player.position - origin) < .002 &&
                    card("previous", "Previous frame") && frameCode(video) == firstFrame;
            })) {
                qCritical() << "step origin" << origin << firstFrame << "now" << player.position << frameCode(video);
                return false;
            }
            if (!output.isEmpty()) capture().save(output + ".frame.png");
            if (!keyPress(Qt::Key_Comma) || !until("repeated backstep reaches the adjacent frame", [&] {
                return player.paused && std::abs(player.position - origin + 1./24) < .002 &&
                    frameCode(video) == (firstFrame + 31) % 32;
            })) return false;
            if (!space() || !until("resuming after frame inspection restores the original decoder", [&] {
                if (player.paused || player.position < origin + .05) return false;
                char *active = mpv_get_property_string(player.handle(), "hwdec-current");
                const bool restored = startingDecoder == QByteArray(active);
                mpv_free(active);
                return restored;
            })) return false;
            if (startingDecoder.startsWith("videotoolbox")) {
                // Changing the decoder back makes mpv seek. Sound that starts before then is cut off again.
                const auto held = [&] {
                    int flag = 0;
                    return mpv_get_property(player.handle(), "pause", MPV_FORMAT_FLAG, &flag) >= 0 && flag;
                };
                const auto stepBack = [&] {
                    if (!player.paused) player.togglePause();
                    if (!stopped("playback stops before a step back")) return false;
                    const double from = player.position;
                    navigation->frame(-1);
                    return until("a step back before resuming", [&] {
                        char *active = mpv_get_property_string(player.handle(), "hwdec-current");
                        const bool software = !QByteArray(active).startsWith("videotoolbox");
                        mpv_free(active);
                        int seeking = 1;
                        return software && player.paused && player.position < from &&
                            mpv_get_property(player.handle(), "seeking", MPV_FORMAT_FLAG, &seeking) >= 0 && !seeking;
                    });
                };
                if (!stepBack()) return false;
                player.togglePause();
                if (player.paused || !held()) {
                    qCritical("FAIL resuming after a step back waits for the decoder");
                    return false;
                }
                const double before = player.position;
                if (!until("playback resumes once the decoder is back", [&] { return !held() && !player.paused && player.position > before + .1; })) return false;
                // Pausing meanwhile keeps it paused, and so does stepping again.
                if (!stepBack()) return false;
                player.togglePause();
                player.togglePause();
                QElapsedTimer waited;
                waited.start();
                if (!player.paused || !until("a pause replaces a waiting resume", [&] { return waited.elapsed() > 600; }) || !player.paused || !held()) return false;
                player.togglePause();
                if (!until("playback resumes after that", [&] { return !held() && !player.paused; }) || !stepBack()) return false;
                player.togglePause();
                navigation->frame(-1);
                waited.start();
                if (!until("a step replaces a waiting resume", [&] { return waited.elapsed() > 600; }) || !player.paused || !held()) return false;
                // A drag that starts meanwhile plays on when it ends.
                player.togglePause();
                if (!until("playback resumes after the step", [&] { return !held() && !player.paused; }) || !stepBack()) return false;
                player.togglePause();
                player.beginScrub();
                player.scrub(origin);
                player.endScrub();
                if (!until("a drag during a waiting resume plays on", [&] { return !held() && !player.paused && player.position > origin + .05; })) return false;
                // mpv can drop a seek for the one that comes with the decoder, and Player's own position wouldn't show it.
                if (!stepBack()) return false;
                player.togglePause();
                player.seek(8.);
                if (!until("a seek during a waiting resume isn't lost", [&] {
                    double engine = 0;
                    return !held() && !player.paused && mpv_get_property(player.handle(), "time-pos", MPV_FORMAT_DOUBLE, &engine) >= 0 &&
                        engine > 8.05 && engine < 10.;
                })) return false;
                // mpv's own seek for the decoder must not replace the viewer's, whichever comes first.
                for (int i = 0; i < 10; ++i) {
                    if (!stepBack()) return false;
                    const double target = i % 4 < 2 ? 8 : 2;
                    if (i % 2) player.seek(target);
                    player.togglePause();
                    if (i % 2 == 0) player.seek(target);
                    QThread::msleep(200);
                    if (!until("a seek next to a decoder change is kept", [&] {
                        double time = 0;
                        return !held() && !player.paused && mpv_get_property(player.handle(), "time-pos", MPV_FORMAT_DOUBLE, &time) >= 0 &&
                            time > target + .1 && time < target + 1.5 && std::abs(player.position - time) < .2;
                    })) return false;
                }
                // After a track change Player seeks to the current picture before it steps. Resuming meanwhile sends that
                // seek again, not the last one the viewer made.
                player.seek(1);
                if (!until("playback runs well past its last seek", [&] { return !player.paused && player.position > 4; }) || !stepBack()) return false;
                const double inspected = player.position;
                player.chooseTrack(false, player.subtitleTracks.first().toMap()["trackId"].toInt());
                navigation->frame(-1);
                player.togglePause();
                double resumed = -1;
                if (!until("playback resumes after a track change and a step back", [&] {
                    return !held() && !player.paused && mpv_get_property(player.handle(), "time-pos", MPV_FORMAT_DOUBLE, &resumed) >= 0;
                })) return false;
                if (std::abs(resumed - inspected) > 1) {
                    qCritical("FAIL it resumes where it was, %.3f, not at %.3f", inspected, resumed);
                    return false;
                }
                player.chooseTrack(false, 0);
            } else if (!space()) return false;
            if (!player.paused) player.togglePause();
            for (int i = 0; i < 5; ++i) {
                const double target = i % 2 ? 8 : 3;
                navigation->frame(-1);
                player.seek(target);
                QThread::msleep(100);
                if (!until("a seek right after a step back is kept", [&] {
                    double time = 0;
                    return player.paused && std::abs(player.position - target) < .05 &&
                        mpv_get_property(player.handle(), "time-pos", MPV_FORMAT_DOUBLE, &time) >= 0 && std::abs(time - target) < .05;
                })) return false;
            }
            // Right after a pause, Player has yet to hear where mpv stopped. A mark made then still belongs there.
            for (int i = 0; i < 10; ++i) {
                if (!player.paused) player.togglePause();
                player.seek(3);
                player.togglePause();
                if (!until("playback runs before a mark", [&] { return !player.paused && player.position > 3.2; })) return false;
                // A busy window leaves Player's own time further behind.
                QThread::msleep(60);
                player.togglePause();
                double marked = 0;
                if (i % 2) marked = player.settledPosition();
                else {
                    navigation->markCurrent();
                    marked = navigation->bookmarks().last().toMap().value("time").toDouble();
                    navigation->removeAll();
                }
                if (!stopped("playback stops at a mark")) return false;
                if (std::abs(marked - player.position) > .001) {
                    qWarning("FAIL a mark right after a pause is where playback stopped: %.3f, not %.3f", marked, player.position);
                    return false;
                }
            }
            qInfo("PASS a mark right after a pause is where playback stopped");
            player.seek(origin);
            navigation->markCurrent();
            navigation->mark(5.05, "  second   cue ");
            navigation->mark(5.08, "");
            if (!until("bookmarks collapse near duplicates and clean labels", [&] {
                const auto marks = navigation->bookmarks();
                return marks.size() == 2 && marks.last().toMap().value("label") == "second cue" &&
                    !marks.first().toMap().value("label").toString().isEmpty();
            })) return false;
            if (navigation->mark(5.02, "conflict", 0) || !navigation->mark(5.6, "Later", 0)) return false;
            navigation->visit(1);
            navigation->bookmark(-1);
            if (!until("edited bookmarks sort and disambiguate shared seconds", [&] {
                return navigation->bookmarkClock(5.05) == "0:05.0" && navigation->bookmarkClock(5.6) == "0:05.6" &&
                    std::abs(player.position - 5.05) < .1 && card("bookmark", "Bookmark 0:05.0 · second cue", true);
            })) return false;
            navigation->bookmark(1);
            navigation->remove();
            navigation->restore();
            navigation->removeAll();
            navigation->mark(5.6, "New label");
            navigation->restore();
            if (!until("bookmark undo preserves newer edits", [&] {
                const auto marks = navigation->bookmarks();
                return marks.size() == 2 && marks.last().toMap().value("label") == "New label" &&
                    !navigation->removedCount();
            })) return false;
            player.seek(6);
        }
