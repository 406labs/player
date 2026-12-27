        {
            // A–B loop on the 12-second fixture, paused at 6 s after the navigation checks.
            auto &loop = player.abLoop;
            auto *clipEditor = qobject_cast<ClipExport *>(qmlContext(&root)->contextProperty("clips").value<QObject *>());
            auto *band = visualChild(timeline, "loopBand");
            auto *startMarker = visualChild(timeline, "loopStartMarker");
            auto *endMarker = visualChild(timeline, "loopEndMarker");
            auto *startHandle = visualChild(timeline, "loopStartHandle");
            auto *endHandle = visualChild(timeline, "loopEndHandle");
            auto *endTime = visualChild(timeline, "loopEndTime");
            auto *track = item("progressTrack");
            if (!clipEditor || !band || !startMarker || !endMarker || !startHandle || !endHandle || !endTime || !track) {
                qCritical("FAIL missing loop controls");
                return false;
            }
            const auto engine = [&](const char *name) {
                char *value = mpv_get_property_string(player.handle(), name);
                const QByteArray text(value);
                mpv_free(value);
                bool number = false;
                const double time = text.toDouble(&number);
                return number ? time : -1.;
            };
            const auto engineLoops = [&] {
                return std::abs(engine("ab-loop-a") - loop.start()) < .01 && std::abs(engine("ab-loop-b") - loop.end()) < .01;
            };
            const auto engineOff = loopEnginesOff;
            const auto clock = [&](double time) { return player.navigation.timestamp(time); };
            // The player and mpv agree once a seek has settled.
            const auto settledAt = [&](double time, double within = .15) {
                double engineTime = -1;
                int seeking = 1;
                return std::abs(player.position - time) < within &&
                    mpv_get_property(player.handle(), "seeking", MPV_FORMAT_FLAG, &seeking) >= 0 && !seeking &&
                    mpv_get_property(player.handle(), "time-pos", MPV_FORMAT_DOUBLE, &engineTime) >= 0 &&
                    std::abs(engineTime - time) < within;
            };
            const auto settle = [&](const char *name, double time) {
                player.seek(time);
                return until(name, [&] { return settledAt(time, .05); });
            };
            const auto press = loopKey;
            // Marks a loop while paused: the start here, the end after a seek.
            const auto mark = [&](double from, double to, double playhead) {
                return settle("the loop start is ready", from) && press() && loop.pending() &&
                    settle("the loop end is ready", to) && press() && loop.looping() &&
                    settle("the playhead is inside the loop", playhead) && loop.looping();
            };
            const auto cleared = [&](const char *name) {
                return until(name, [&] { return !loop.pending() && !loop.looping() && engineOff() && card("loop", "Loop cleared"); });
            };
            const auto barX = [&](QQuickItem *bar) { return bar->mapToScene({bar->width() / 2, 0}).x(); };
            const auto trackX = [&](double time) { return track->mapToScene({track->width() * time / player.duration, 0}).x(); };
            const QPointF middle = timeline->mapToScene({0, timeline->height() / 2});
            const auto dragGrip = [&](double fromX, double pixels, auto during) {
                const QPointF from(fromX, middle.y());
                mouse(from, QEvent::MouseButtonPress, Qt::LeftButton);
                mouse(from + QPointF(pixels / 2, 0), QEvent::MouseMove, Qt::LeftButton);
                mouse(from + QPointF(pixels, 0), QEvent::MouseMove, Qt::LeftButton);
                const bool ok = during();
                mouse(from + QPointF(pixels, 0), QEvent::MouseButtonRelease, Qt::NoButton);
                return ok;
            };

            // The first press marks the start, the second loops, and mpv returns to the start on its own.
            if (!settle("the loop starts from one second", 1)) return false;
            if (player.paused) player.togglePause();
            if (!until("playback runs before the loop start", [&] { return !player.paused && player.position > 1.05 && player.position < 1.6; })) return false;
            press();
            if (!until("L marks the loop start with its time and leaves mpv alone", [&] {
                return loop.pending() && loop.start() > 1 && loop.start() < 1.7 && engineOff() &&
                    card("loop", "Loop start · " + clock(loop.start())) && startMarker->isVisible() &&
                    !band->isVisible() && !endHandle->isVisible();
            })) return false;
            if (!until("playback reaches the loop end", [&] { return player.position > loop.start() + 1; })) return false;
            press();
            if (!until("a second L loops the passage in mpv", [&] {
                return loop.looping() && engineLoops() && card("loop", "Looping " + clock(loop.start()) + "–" + clock(loop.end())) &&
                    band->isVisible() && endHandle->isVisible();
            })) return false;
            {
                int returns = 0;
                double last = player.position;
                bool stayed = true;
                if (!until("playback returns to the loop start each time it reaches the end", [&] {
                    if (player.position < last - .5) {
                        ++returns;
                        stayed = stayed && player.position < loop.start() + .4;
                    }
                    stayed = stayed && player.position < loop.end() + .3;
                    last = player.position;
                    return returns >= 2;
                }) || !stayed) {
                    qCritical("FAIL the loop keeps playback inside the passage");
                    return false;
                }
            }
            const double passed = loop.end();
            press();
            if (!cleared("a third L clears the loop and mpv's ends")) return false;
            if (!until("playback carries on past the old end", [&] { return player.position > passed + .3; })) return false;
            if (!player.paused) player.togglePause();

            // An end marked while paused loops once playback resumes.
            if (!mark(2, 3, 3)) return false;
            player.togglePause();
            {
                int returns = 0;
                double last = player.position;
                bool stayed = true;
                if (!until("playback resumed on an end marked while paused returns to the start", [&] {
                    if (player.position < last - .5) ++returns;
                    stayed = stayed && player.position < loop.end() + .3;
                    last = player.position;
                    return returns >= 1;
                }) || !stayed) { qCritical("FAIL playback ran past an end marked while paused"); return false; }
            }
            if (!player.paused) player.togglePause();
            if (!press() || loop.looping()) return false;

            // An end on the start is refused, and a seek before a waiting start clears it.
            if (!settle("paused at six seconds", 6) || !press() || !until("a paused L marks the start", [&] {
                return loop.pending() && card("loop", "Loop start · 0:06") && engineOff() && startMarker->isVisible() &&
                    std::abs(barX(startMarker) - trackX(loop.start())) < 1.5 && !band->isVisible() && !startHandle->isVisible();
            })) return false;
            press();
            if (!until("an end on the start is refused and keeps the start", [&] {
                return loop.pending() && std::abs(loop.start() - 6) < .05 && card("loop", "Choose an end after the loop start");
            })) return false;
            if (!keyPress(Qt::Key_Left, Qt::ShiftModifier) || !cleared("a seek before the waiting start clears it")) return false;
            if (!settle("paused at two seconds", 2) || !press() || !keyPress(Qt::Key_Right, Qt::ShiftModifier) ||
                !until("seeking past the waiting start keeps it", [&] {
                return settledAt(7) && loop.pending() && std::abs(loop.start() - 2) < .05;
            })) return false;
            press();
            if (!until("the end after a seek loops the gap between", [&] {
                return loop.looping() && engineLoops() && card("loop", "Looping 0:02–0:07");
            })) return false;

            // Seeks inside the passage keep it, and any seek outside clears it.
            click(timeline, 4. / 12);
            if (!until("a timeline click inside the loop keeps it", [&] {
                return settledAt(4, .3) && loop.looping() && engineLoops();
            })) return false;
            pointer(timeline, 4. / 12, QEvent::MouseButtonPress);
            mouse(timeline->mapToScene({timeline->width() * 11 / 12, timeline->height() / 2}), QEvent::MouseMove, Qt::LeftButton);
            mouse(timeline->mapToScene({timeline->width() * 5 / 12, timeline->height() / 2}), QEvent::MouseMove, Qt::LeftButton);
            pointer(timeline, 5. / 12, QEvent::MouseButtonRelease);
            if (!until("a scrub that passes outside and ends inside keeps the loop", [&] {
                return settledAt(5, .3) && loop.looping() && engineLoops();
            })) return false;
            player.navigation.jump(9);
            if (!cleared("Jump to time outside the loop clears it")) return false;
            if (!mark(3, 4.5, 4)) return false;
            player.navigation.visit(1);
            if (!cleared("a bookmark outside the loop clears it")) return false;
            if (!mark(1, 2, 1.5) || !keyPress(Qt::Key_Right) || !cleared("Right out of the loop clears it") ||
                !until("Right lands ten seconds on", [&] { return settledAt(11.5); })) return false;
            if (!mark(8, 10, 9) || !keyPress(Qt::Key_Left) || !cleared("Left out of the loop clears it")) return false;

            // The clip editor moves the playhead itself, so it ends the loop and L waits for it to close.
            if (!mark(1, 2, 1.5)) return false;
            clipEditor->toggle();
            if (!until("opening the clip editor clears the loop", [&] {
                return clipEditor->isEditing() && !loop.looping() && engineOff();
            })) return false;
            if (press() || loop.pending()) { qCritical("FAIL L marks a loop while the clip editor is open"); return false; }
            qInfo("PASS L does nothing while the clip editor is open");
            clipEditor->toggle();
            if (!until("the clip editor closes", [&] { return !clipEditor->isEditing() && player.paused; })) return false;

            // The band spans the passage, and each handle drags its end a tenth of a second per pixel.
            if (!mark(1, 3, 2)) return false;
            if (!until("the band spans the loop", [&] {
                const auto box = band->mapRectToScene(band->boundingRect());
                return band->isVisible() && std::abs(box.left() - trackX(1)) < 1.5 && std::abs(box.right() - trackX(3)) < 1.5;
            })) return false;
            if (!dragGrip(barX(endMarker), 20, [&] {
                return until("dragging the end handle moves it from where it was and shows its time", [&] {
                    return std::abs(loop.end() - 5) < .02 && engineLoops() && endTime->isVisible() &&
                        endTime->childItems().value(0) && endTime->childItems().value(0)->property("text") == "Loop end · 0:05" &&
                        !timeline->property("pressed").toBool();
                });
            })) return false;
            if (!until("releasing the end handle keeps the playhead inside", [&] {
                return loop.looping() && settledAt(2, .05) && !endTime->isVisible();
            })) return false;
            dragGrip(barX(endMarker), -35, [] { return true; });
            if (!until("an end dragged before the playhead sends it back to the start", [&] {
                return loop.looping() && std::abs(loop.end() - 1.5) < .02 && engineLoops() && settledAt(1, .05);
            })) return false;
            dragGrip(barX(startMarker), 200, [] { return true; });
            if (!until("the start stops a tenth before the end", [&] {
                return loop.looping() && std::abs(loop.start() - 1.4) < .02 && engineLoops() && settledAt(1.4, .05);
            })) return false;
            // A passage narrower than the handles splits them at its middle, even where their bars overlap.
            const double eightPixels = 8 * player.duration / track->width();
            if (!press() || !mark(1, 1 + eightPixels, 1 + eightPixels / 2)) return false;
            const double narrowStart = loop.start(), narrowEnd = loop.end();
            dragGrip(barX(endMarker) - 1, 10, [] { return true; });
            if (!until("a press inside a narrow loop right of its middle drags the end", [&] {
                return loop.looping() && loop.start() == narrowStart && std::abs(loop.end() - narrowEnd - 1) < .02 && engineLoops();
            })) return false;
            dragGrip(barX(endMarker), -10, [] { return true; });
            dragGrip(barX(startMarker) + 1, -10, [] { return true; });
            if (!until("a press inside a narrow loop left of its middle drags the start", [&] {
                return loop.looping() && std::abs(loop.start() - narrowStart + 1) < .02 && std::abs(loop.end() - narrowEnd) < .02 && engineLoops();
            })) return false;
            pointer(video, .5, QEvent::MouseMove);
            pointer(timeline, .6 / 12, QEvent::MouseMove);
            if (!until("hovering inside the loop names it", [&] {
                const auto text = item("previewTime")->property("text").toString();
                return text.startsWith("Loop · ") && text.endsWith("0:00");
            })) return false;
            pointer(video, .5, QEvent::MouseMove);
            // A bookmark marker takes no presses, so the track under it still scrubs.
            const double bookmark = player.navigation.bookmarks().value(1).toMap().value("time").toDouble();
            const QPointF onBookmark(trackX(bookmark), middle.y() - 6);
            mouse(onBookmark, QEvent::MouseButtonPress, Qt::LeftButton);
            const bool scrubbed = timeline->property("pressed").toBool();
            mouse(onBookmark, QEvent::MouseButtonRelease, Qt::NoButton);
            if (!scrubbed || !cleared("pressing a bookmark marker outside the loop scrubs there and clears it") ||
                !until("the scrub lands on the bookmark", [&] { return settledAt(bookmark, .2); })) return false;

            // Playback resumed on a loop's end starts at its start, and Player follows it at once.
            const auto pauseNow = [&] { if (!player.paused) player.togglePause(); return player.paused; };
            const auto stays = [&](const char *name, double from, double past) {
                bool held = true;
                const bool done = until(name, [&] {
                    held = held && player.position >= from - .1 && player.position < loop.end() + .3;
                    return !player.paused && player.position > past;
                });
                if (done && !held) qCritical("FAIL %s: playback left the loop at %f", name, player.position);
                return done && held;
            };
            for (int run = 0; run < 3; ++run) {
                if (!pauseNow() || !settle("paused at the start of an unsettled loop", 2) || !press() || !loop.pending()) return false;
                player.seek(9);
                if (!press() || !loop.looping()) return false;
                player.togglePause();
                QElapsedTimer resumed;
                resumed.start();
                if (!until("playback runs for a while after resuming on the loop end", [&] { return resumed.elapsed() > 750; })) return false;
                const double skipped = player.position + 5;
                player.skip(5);
                if (skipped > 8.9 || !until("a skip right after resuming on the loop end lands inside it", [&] {
                    return loop.looping() && settledAt(skipped, .3);
                })) {
                    qCritical() << "FAIL Player kept its position after the first wrap" << skipped << player.position;
                    return false;
                }
                if (!pauseNow() || !press() || loop.looping()) return false;
            }
            // On 24 fps mpv reports the end of the file a frame before an end, and Play still starts at the loop start.
            if (!pauseNow() || !mark(2, 4, 3.97)) return false;
            player.togglePause();
            if (!stays("Play on a loop that mpv ended starts at the loop start", loop.start(), loop.start() + .3)) return false;
            if (!pauseNow() || !press() || loop.looping()) return false;

            // A waiting start keeps the file open at its end, under any completion policy, for its end to be marked.
            {
                const auto policy = player.videoPolicy();
                auto *prompt = root.findChild<QObject *>("nextPrompt");
                const QString title = player.title;
                const auto waits = [&](const char *name) {
                    QElapsedTimer ended;
                    bool held = true;
                    const bool done = until(name, [&] {
                        int eof = 0;
                        mpv_get_property(player.handle(), "eof-reached", MPV_FORMAT_FLAG, &eof);
                        held = held && player.title == title && player.nextFile.isEmpty() && prompt && !prompt->property("visible").toBool();
                        if (eof && !ended.isValid()) ended.start();
                        return ended.isValid() && ended.elapsed() > 800 && player.paused && loop.pending() && engineOff();
                    });
                    if (done && !held) qCritical("FAIL %s: the file completed", name);
                    return done && held;
                };
                player.setVideoPolicy("ask");
                if (!settle("paused at the waiting start", 2) || !press() || !loop.pending() || !settle("paused before the end of the file", 11.5)) return false;
                player.togglePause();
                if (!waits("a waiting start at the end of the file never asks for the next file")) return false;
                player.setVideoPolicy("always");
                if (!settle("paused before the end of the file again", 11.5)) return false;
                player.togglePause();
                if (!waits("a waiting start at the end of the file never opens the next file")) return false;
                if (!press() || !until("the end marked at the end of the file loops", [&] { return loop.looping() && engineLoops(); })) return false;
                player.togglePause();
                if (!stays("Play at the end of the file starts the new loop at its start", loop.start(), loop.start() + .3)) return false;
                if (!pauseNow() || !press() || loop.looping()) return false;
                player.setVideoPolicy(policy);
            }

            // mpv ends the audio at a short loop's end ahead of the picture. Clearing the loop, dragging its end
            // later or opening the clip editor brings the sound back, wherever in the pass it happens.
            {
                const auto audible = [&] {
                    double audioTime = -1;
                    return !player.paused && mpv_get_property(player.handle(), "audio-pts", MPV_FORMAT_DOUBLE, &audioTime) >= 0 &&
                        audioTime >= 0;
                };
                const auto wait = [&](qint64 milliseconds) {
                    QElapsedTimer waited;
                    waited.start();
                    return until("time passes during the short loop checks", [&] { return waited.elapsed() >= milliseconds; });
                };
                // The sound is back once it plays past the short loop's end, where mpv had stopped it. The picture can
                // play on for 0.8 s without it. A slow computer takes a while to start either, which doesn't count.
                const auto soundAfter = [&](const char *name, double end) {
                    const double from = engine("time-pos");
                    bool silent = false;
                    if (!until("a short loop's sound or picture plays on", [&] {
                        silent = !audible() && engine("time-pos") > from + .8;
                        return silent || (audible() && engine("audio-pts") > end + .1);
                    })) return false;
                    if (silent) {
                        qCritical("FAIL %s: the video plays on without audio at %f", name, player.position);
                        return false;
                    }
                    qInfo("PASS %s", name);
                    return true;
                };
                // Whether mpv has ended the audio of this pass while the picture is still inside it.
                const auto ended = [&] {
                    const double time = engine("time-pos");
                    int seeking = 1;
                    return !audible() && time >= loop.start() - .05 && time < loop.end() &&
                        mpv_get_property(player.handle(), "seeking", MPV_FORMAT_FLAG, &seeking) >= 0 && !seeking;
                };
                // A loop of length milliseconds marked while playing, left to repeat, then caught at the given point in a pass.
                const auto shortLoop = [&](qint64 length, bool silent) {
                    if (!pauseNow() || !settle("paused before a short loop", 2)) return false;
                    player.togglePause();
                    if (!until("audio plays before the short loop", [&] { return audible() && player.position > 2.1; })) return false;
                    if (!press() || !loop.pending() || !until("the picture plays a short loop's length", [&] {
                        return engine("time-pos") >= loop.start() + length / 1000.;
                    }) || !press() || !loop.looping() || !wait(2 * length)) return false;
                    // A slow computer can keep missing that point, and the sound has to return from any other too.
                    QElapsedTimer looking;
                    looking.start();
                    bool caught = false;
                    if (!until("a short loop has repeated", [&] {
                        caught = silent ? ended() : audible();
                        return caught || looking.elapsed() > 3000;
                    })) return false;
                    if (!caught) qInfo("A loop of %lld ms was never seen %s its audio", length, silent ? "without" : "with");
                    return true;
                };
                // The shortest and the longest loop where the sound has ended, which is where it used to stay off, and the
                // longest while it still plays. The busy computer above has one in between.
                struct Pass { qint64 length; bool silent; };
                constexpr Pass passes[] = {{120, true}, {420, true}, {420, false}};
                {
                    // Player's thread is busy from the moment the loop begins until mpv has ended its audio, so
                    // Player still counts the seek to the loop's start as underway when L clears the loop.
                    if (!pauseNow() || !settle("paused before a loop on a busy computer", 2)) return false;
                    player.togglePause();
                    if (!wait(300) || !press() || !loop.pending() || !wait(300) || !press() || !loop.looping()) return false;
                    QElapsedTimer busy;
                    busy.start();
                    bool silent = false;
                    while (!silent && busy.elapsed() < 10000) {
                        frame();
                        QThread::msleep(5);
                        const double time = engine("time-pos");
                        int seeking = 1;
                        silent = !audible() && time >= loop.start() - .05 && time < loop.end() - .1 &&
                            mpv_get_property(player.handle(), "seeking", MPV_FORMAT_FLAG, &seeking) >= 0 && !seeking;
                    }
                    if (!silent) { qCritical("FAIL mpv ends a short loop's audio ahead of the picture"); return false; }
                    const double end = loop.end();
                    if (!press() || loop.looping() || !soundAfter("clearing a short loop on a busy computer keeps the sound", end)) return false;
                }
                for (const auto &[length, silent] : passes) {
                    if (!shortLoop(length, silent)) return false;
                    const double end = loop.end();
                    if (!press() || loop.looping() || !soundAfter("clearing a short loop with L keeps the sound", end)) return false;
                }
                for (const auto &[length, silent] : passes) {
                    if (!shortLoop(length, silent)) return false;
                    const double end = loop.end();
                    loop.grab(true);
                    loop.drag(30);
                    loop.finishAdjust();
                    if (!loop.looping() || loop.end() < loop.start() + 3 || !soundAfter("dragging a short loop's end later keeps the sound", end))
                        return false;
                    if (!press() || loop.looping()) return false;
                }
                for (const auto &[length, silent] : passes) {
                    if (!shortLoop(length, silent)) return false;
                    const double end = loop.end();
                    clipEditor->toggle();
                    if (!until("the clip editor opens over a short loop", [&] { return clipEditor->isEditing() && !loop.looping() && engineOff(); }))
                        return false;
                    clipEditor->toggle();
                    if (!until("the clip editor closes after a short loop", [&] { return !clipEditor->isEditing() && player.paused; })) return false;
                    player.togglePause();
                    if (!soundAfter("playback resumed after the clip editor ended a short loop keeps the sound", end)) return false;
                }
                if (!pauseNow()) return false;
            }

            // Leave a loop running over the saved position for the next file.
            if (!mark(5, 7, 6)) return false;
        }
