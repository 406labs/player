        {
            // The video has silent audio apart from 0.1 s tones: 2.4, 6.4 and 9.4 s
            // on the first track, 3.1 and 8.1 s on the second.
            window.resize(1120, 740);
            player.open(QFileInfo(originalFile).dir().filePath("Sync/Bursts.mkv"));
            if (!until("file with known sounds opens", [&] {
                return player.loaded && player.title == "Bursts.mkv" && player.audioTracks.size() == 2 && !player.subtitleTracks.isEmpty();
            })) return false;
            if (!player.paused) player.togglePause();
            player.seek(6.);
            player.chooseTrack(true, player.audioTracks.first().toMap()["trackId"].toInt());
            player.chooseTrack(false, player.subtitleTracks.first().toMap()["trackId"].toInt());
            const auto soundAt = [](const auto &wave, double time) {
                const auto loudest = [&](double start) {
                    double peak = 0;
                    for (const auto &value : wave.peaks(start, .06, 6)) peak = qMax(peak, value.toDouble());
                    return peak;
                };
                return loudest(time + .02) > .5 && loudest(time - .1) < .05 && loudest(time + .14) < .05;
            };
            const auto toggle = [&](const char *name, const char *keys) {
                auto *shortcut = root.findChild<QObject *>(name);
                return shortcut && shortcut->property("enabled").toBool() && shortcut->property("sequence").toString() == keys
                    && QMetaObject::invokeMethod(shortcut, "activated");
            };
            auto *audioWave = qobject_cast<AudioWaveform *>(qmlContext(&root)->contextProperty("audioWave").value<QObject *>());
            if (!audioWave || !toggle("toggleVisualSync", "Ctrl+S")) return false;
            auto *panel = item("visualSync");
            auto *plot = item("syncTimeline");
            auto *lane = item("audioDrag");
            if (!panel || !plot || !lane || !until("visual subtitle sync draws each sound where it plays", [&] {
                return panel->opacity() == 1 && sync->rows().size() == 2 && std::abs(player.position - 6.) < .01 &&
                    audioWave->status().isEmpty() && soundAt(*audioWave, 2.4) && soundAt(*audioWave, 6.4) && soundAt(*audioWave, 9.4);
            })) return false;
            player.setDelay(true, .2);
            if (!soundAt(*audioWave, 2.6) || !soundAt(*audioWave, 6.6) || soundAt(*audioWave, 6.4) || !audioWave->status().isEmpty()) {
                qCritical("FAIL subtitle waveform moves with the audio offset without decoding again");
                return false;
            }
            qInfo("PASS subtitle waveform moves with the audio offset without decoding again");
            auto *undoShift = item("syncUndo");
            const auto undoKey = [&] { return toggle("undoSyncShift", "Ctrl+Z"); };
            if (!undoShift || !undoShift->isEnabled() || !undoKey() || !until("Undo restores an audio offset without creating another edit", [&] {
                return player.audioDelay == 0 && !sync->canUndo() && !undoShift->isEnabled();
            })) return false;
            const auto secondLine = [&]() -> QQuickItem * {
                for (auto *child : plot->childItems())
                    if (child->objectName() == "waveformCue" && child->property("modelData").toMap()["index"].toInt() == 1) return child;
                return nullptr;
            };
            if (!until("subtitle waveform returns with the offset", [&] { return soundAt(*audioWave, 6.4) && secondLine(); })) return false;
            {
                auto *line = secondLine();
                const auto from = line->mapToScene(line->boundingRect().center());
                const auto to = from + QPointF(.25 * plot->width() / panel->property("span").toDouble(), 0);
                mouse(from, QEvent::MouseButtonPress, Qt::LeftButton);
                mouse(to, QEvent::MouseMove, Qt::LeftButton);
                mouse(to, QEvent::MouseButtonRelease, Qt::NoButton);
            }
            if (!until("a subtitle line snaps to the start of a sound", [&] {
                return std::abs(player.timing().offset - .3) < .011;
            })) return false;
            sync->undo();
            if (!toggle("toggleVisualSync", "Ctrl+S") || !until("visual subtitle sync closes", [&] { return !panel->isVisible(); })) return false;

            const auto engineDelay = [&] {
                double value = 99;
                mpv_get_property(player.handle(), "audio-delay", MPV_FORMAT_DOUBLE, &value);
                return value;
            };
            const auto offsetIs = [&](double value) {
                return std::abs(player.audioDelay - value) < .001 && std::abs(engineDelay() - value) < .001 &&
                    std::abs(lane->property("offset").toDouble() - value) < .001 && !panel->property("gesture").toBool();
            };
            const auto enginePaused = [&] {
                int paused = 0;
                mpv_get_property(player.handle(), "pause", MPV_FORMAT_FLAG, &paused);
                return bool(paused);
            };
            const auto at = [&](double time) {
                return plot->mapToScene({(time - panel->property("origin").toDouble()) * plot->width() /
                                         panel->property("span").toDouble(), lane->y() + lane->height() / 2});
            };
            const auto press = [&](double time, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
                mouse(at(time), QEvent::MouseButtonPress, Qt::LeftButton, modifiers);
            };
            const auto move = [&](double time, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
                mouse(at(time), QEvent::MouseMove, Qt::LeftButton, modifiers);
            };
            const auto release = [&](double time) { mouse(at(time), QEvent::MouseButtonRelease, Qt::NoButton); };
            const auto audioSync = [&] { return QMetaObject::invokeMethod(&root, "toggleAudioSync"); };
            if (root.findChild<QObject *>("toggleAudioSync") || item("syncEarlierFine") || item("syncLaterFine")) {
                qCritical("FAIL obsolete audio shortcut or timing buttons still present");
                return false;
            }
            const auto escape = [&] { return toggle("escape", "Escape"); };

            // A closing menu gives focus back only once it has faded out.
            const auto focusStays = [&](const char *name) {
                QElapsedTimer settled;
                settled.start();
                return until(name, [&] { return settled.elapsed() > 400 && window.activeFocusItem() == plot; });
            };

            player.setDelay(false, .5);
            const auto fullSize = video->size();
            if (!audioSync() || !waitForSlide("audio sync slides in over a stable video surface", [&] {
                return panel->opacity() > 0 && panel->opacity() < 1 && video->size() == fullSize;
            })) return false;
            if (!until("audio sync opens below the controls and draws each sound", [&] {
                return panel->opacity() == 1 && rail->y() + rail->height() == panel->y() && root.property("audioSyncOpen").toBool() &&
                    soundAt(*audioWave, 2.4) && soundAt(*audioWave, 6.4) && soundAt(*audioWave, 9.4);
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".audio-sync.png");

            // Before any click, so nothing but opening the panel gives the timeline focus.
            if (window.activeFocusItem() != plot) {
                qCritical() << "FAIL opening the panel focuses the timeline" << window.activeFocusItem();
                return false;
            }
            // Plain and Shift arrows seek as everywhere else, without moving either track.
            struct Seek { Qt::Key key; Qt::KeyboardModifiers modifiers; double target; };
            for (const Seek &seek : {Seek{Qt::Key_Left, Qt::ShiftModifier, 1.}, Seek{Qt::Key_Right, Qt::NoModifier, 11.},
                                     Seek{Qt::Key_Left, Qt::NoModifier, 1.}, Seek{Qt::Key_Right, Qt::ShiftModifier, 6.}}) {
                if (!keyPress(seek.key, seek.modifiers) || !until("arrow keys seek in the sync timeline and leave timing alone", [&] {
                    return std::abs(player.position - seek.target) < .01 && offsetIs(0) && std::abs(player.timing().offset - .5) < .001
                        && window.activeFocusItem() == plot;
                })) return false;
            }
            if (!keyPress(Qt::Key_Right, Qt::ControlModifier) || !offsetIs(.1) || std::abs(player.position - 6.) > .01) {
                qCritical() << "FAIL Ctrl+arrow adjusts audio as soon as the panel opens" << player.audioDelay << player.position;
                return false;
            }
            qInfo("PASS Ctrl+arrow adjusts audio as soon as the panel opens");
            player.setDelay(true, 0);

            {
                // Wider than 4000 pixels, where the number of peaks reaches its limit.
                auto *graph = plot->findChild<QQuickItem *>("waveformGraph");
                const double normal = plot->width(), wide = 5120;
                plot->setWidth(wide);
                const double expected = plot->mapToScene({}).x() +
                    (2.45 - panel->property("origin").toDouble()) * wide / panel->property("span").toDouble();
                const double high = graph->mapToScene({0, graph->height() / 4}).y();
                double found = -1;
                const bool aligned = until("a very wide waveform stays aligned with the time ruler", [&] {
                    const auto image = capture();
                    const double scale = double(image.width()) / window.width();
                    const auto pixel = [&](double x) { return image.pixelColor(qRound(x * scale), qRound(high * scale)); };
                    // Only a tone reaches this high. Average the columns it fills near 2.4 s.
                    const int empty = pixel(expected - 60).lightness();
                    double sum = 0;
                    int columns = 0;
                    for (int x = qRound(expected) - 60; x <= expected + 60; ++x) {
                        if (std::abs(pixel(x).lightness() - empty) < 40) continue;
                        sum += x;
                        ++columns;
                    }
                    found = columns ? sum / columns : -1;
                    return columns && std::abs(found - expected) < 8;
                });
                plot->setWidth(normal);
                if (!aligned) {
                    qCritical() << "wide waveform: tone at" << found << "expected" << expected;
                    return false;
                }
            }

            // Match the sound at 6.4 s to the picture at 6 s.
            // The panel leaves black bars beside the picture, so read its frame number (modulo 32) inside them.
            const auto frameNumber = [&] {
                const auto image = capture();
                const double height = qMin(video->height(), video->width() * 9 / 16), scale = height / 360;
                const QPointF corner((video->width() - 640 * scale) / 2, (video->height() - height) / 2);
                int number = 0;
                for (int bit = 0; bit < 5; ++bit)
                    if (image.pixelColor(video->mapToScene(corner + QPointF(376 + 48 * bit, 90) * scale).toPoint()).green() > 128)
                        number |= 1 << bit;
                return number;
            };
            // Player reports the position of a seek before its frame is drawn. The video has 24 frames per second.
            const int picture = 6 * 24 % 32;
            if (!until("the picture at 6 s is drawn", [&] { return frameNumber() == picture; })) return false;
            if (!secondLine()) return false;
            const auto cuePosition = secondLine()->position();
            press(6.4);
            move(6.2);
            move(5.95);
            if (!secondLine() || secondLine()->position() != cuePosition || !panel->property("gesture").toBool() || std::abs(lane->property("offset").toDouble() + .4) > .001 || engineDelay() != 0) {
                qCritical() << "FAIL dragging previews the snapped offset without applying it" << lane->property("offset");
                return false;
            }
            if (!output.isEmpty()) capture().save(output + ".audio-sync-drag.png");
            player.togglePause();
            release(5.95);
            if (!until("releasing a sound on the line applies its offset and keeps the picture", [&] {
                return offsetIs(-.4) && soundAt(*audioWave, 6.) && audioWave->status().isEmpty() && enginePaused() && player.paused
                    && frameNumber() == picture && std::abs(player.position - 6.) < .01;
            })) return false;
            if (!until("moving the audio leaves subtitle timing alone", [&] {
                return secondLine() && secondLine()->position() == cuePosition && std::abs(player.timing().offset - .5) < .001;
            })) return false;

            // Whichever lane starts a Shift-drag, the same delta previews on both.
            for (bool sound : {true, false}) {
                const auto start = sound ? at(6.) : secondLine()->mapToScene(secondLine()->boundingRect().center());
                const double dx = (sound ? .3 : -.3) * plot->width() / panel->property("span").toDouble();
                const auto end = start + QPointF(dx, 0);
                const auto delta = sound ? .3 : -.3;
                mouse(start, QEvent::MouseButtonPress, Qt::LeftButton, Qt::ShiftModifier);
                mouse(end, QEvent::MouseMove, Qt::LeftButton, Qt::ShiftModifier);
                if (!until(sound ? "Shift-dragging audio previews both lanes" : "Shift-dragging subtitles previews both lanes", [&] {
                    return secondLine() && std::abs(secondLine()->x() - cuePosition.x() - dx) < .01 &&
                        std::abs(plot->property("shift").toDouble() - delta) < .001 &&
                        std::abs(engineDelay() + .4) < .001 && std::abs(player.timing().offset - .5) < .001;
                })) return false;
                mouse(end, QEvent::MouseButtonRelease, Qt::NoButton);
                if (!until("releasing moves both offsets equally and keeps the picture", [&] {
                    return offsetIs(-.4 + delta) && std::abs(player.timing().offset - .5 - delta) < .001 &&
                        soundAt(*audioWave, 6. + delta) && frameNumber() == picture;
                })) return false;
                if (!undoKey() || !until("one Undo restores both offsets and earlier edits", [&] {
                    return offsetIs(-.4) && std::abs(player.timing().offset - .5) < .001 &&
                        secondLine() && secondLine()->position() == cuePosition;
                })) return false;
            }
            press(6., Qt::ShiftModifier);
            move(6.6, Qt::ShiftModifier);
            if (!escape()) return false;
            release(6.6);
            if (!until("Escape cancels both previews", [&] {
                return offsetIs(-.4) && std::abs(player.timing().offset - .5) < .001 && secondLine()->position() == cuePosition;
            })) return false;

            const auto dragSubtitle = [&] {
                auto *line = secondLine();
                const auto from = line->mapToScene(line->boundingRect().center());
                const auto to = from + QPointF(.2 * plot->width() / panel->property("span").toDouble(), 0);
                mouse(from, QEvent::MouseButtonPress, Qt::LeftButton);
                mouse(to, QEvent::MouseMove, Qt::LeftButton, Qt::AltModifier);
                mouse(to, QEvent::MouseButtonRelease, Qt::NoButton);
            };
            dragSubtitle();
            if (!until("dragging a cue in Audio Sync selects subtitles and leaves sound and frame in place", [&] {
                return root.property("visualSyncOpen").toBool() && offsetIs(-.4) && soundAt(*audioWave, 6.) &&
                    std::abs(player.timing().offset - .7) < .001 && frameNumber() == picture;
            })) return false;
            // The dragged second line (6.1 s) stays selected, so the fine step starts there.
            const auto fineStep = [&] {
                return std::abs(player.timing().offset - .7) < .001 && !player.timing().shift(1.) &&
                    std::abs(player.timing().shift(6.1) - .01) < .001;
            };
            if (!keyPress(Qt::Key_Right, Qt::ControlModifier | Qt::ShiftModifier) || !until("the fine step only changes subtitle timing", [&] {
                return offsetIs(-.4) && fineStep();
            })) return false;
            click(item("syncReset"), .5);
            if (!until("resetting subtitles keeps the audio correction", [&] {
                return offsetIs(-.4) && !sync->adjusted() && !player.timing().offset;
            })) return false;
            click(item("audioSyncOffset"), .5);
            if (!keyPress(Qt::Key_Right, Qt::ControlModifier) || !until("the audio offset button directs arrow keys back to audio", [&] {
                return offsetIs(-.3) && !sync->adjusted() && frameNumber() == picture;
            })) return false;
            click(item("syncReset"), .5);
            click(undoShift, .5);
            if (!until("Undo shift restores audio after Reset", [&] { return offsetIs(-.3) && !sync->adjusted(); })) return false;
            if (!undoKey() || !until("Undo reverses the last audio nudge", [&] {
                return offsetIs(-.4) && !sync->adjusted();
            })) return false;
            click(undoShift, .5);
            if (!until("Undo reaches the preceding subtitle reset with audio still selected", [&] {
                return offsetIs(-.4) && fineStep();
            })) return false;
            if (!undoKey() || !undoKey() || !until("Undo reverses the subtitle step and drag independently of audio", [&] {
                return offsetIs(-.4) && std::abs(player.timing().offset - .5) < .001;
            })) return false;
            click(undoShift, .5);
            if (!until("Undo restores the waveform before the drag and keeps the frame", [&] {
                return offsetIs(0) && soundAt(*audioWave, 6.4) && frameNumber() == picture &&
                    std::abs(player.timing().offset - .5) < .001;
            })) return false;
            player.setDelay(true, .2);
            if (!until("another control updates the open panel", [&] { return offsetIs(.2) && soundAt(*audioWave, 6.6); })) return false;
            press(5.);
            move(4.);
            if (!panel->property("gesture").toBool() || !escape()) return false;
            release(4.);
            if (!until("Escape cancels an audio drag and keeps the panel open", [&] {
                return offsetIs(.2) && root.property("audioSyncOpen").toBool() && std::abs(player.position - 6.) < .01;
            })) return false;
            press(5.);
            move(4.);
            player.setDelay(true, .1);
            release(4.);
            if (!until("changing the offset elsewhere cancels a drag", [&] { return offsetIs(.1); })) return false;
            player.setDelay(true, 0);
            press(6.4);
            move(6.);
            player.seek(4.);
            release(6.);
            if (!until("seeking during a drag cancels it", [&] { return offsetIs(0) && std::abs(player.position - 4.) < .05; })) return false;
            player.seek(6.);
            root.setProperty("showEpisodes", true);
            press(6.4);
            move(6.);
            if (!panel->property("gesture").toBool() || !escape()) return false;
            release(6.);
            if (!until("Escape cancels a drag before closing the sidebar", [&] {
                return offsetIs(0) && root.property("showEpisodes").toBool() && std::abs(player.position - 6.) < .01;
            })) return false;
            root.setProperty("showEpisodes", false);

            press(6.4);
            move(5.95, Qt::AltModifier);
            release(5.95);
            if (!until("Alt bypasses snapping to a sound", [&] { return offsetIs(-.45); })) return false;
            player.setDelay(true, 0);
            press(3.);
            release(3.);
            if (!until("a click seeks without changing the offset", [&] { return std::abs(player.position - 3.) < .05 && offsetIs(0); })) return false;

            if (!keyPress(Qt::Key_Left, Qt::ControlModifier) || !offsetIs(-.1) ||
                !keyPress(Qt::Key_Right, Qt::ControlModifier | Qt::ShiftModifier) || !offsetIs(-.09) || std::abs(player.position - 3.) > .05) {
                qCritical() << "FAIL Ctrl+arrow keys adjust audio by 0.1 and 0.01 seconds" << player.audioDelay << player.position;
                return false;
            }
            click(item("syncReset"), .5);
            if (!until("Reset returns the audio offset to zero", [&] { return offsetIs(0); })) return false;

            player.togglePause();
            if (!until("playing with the panel open", [&] { return !player.paused && player.position > 3.3; })) return false;
            press(6.);
            move(5.5, Qt::AltModifier);
            player.togglePause();
            // mpv can report one more frame after it accepts a pause.
            double heldAt = -1;
            QElapsedTimer still;
            const auto steady = [&] {
                if (player.position != heldAt) { heldAt = player.position; still.start(); }
                return still.elapsed() > 250;
            };
            if (!until("dragging holds the picture", steady)) return false;
            const double before = heldAt;
            player.navigation.frame(1);
            still.start();
            if (!until("a drag waits out frame stepping", steady)) return false;
            if (heldAt != before || !panel->property("gesture").toBool() || feedback->property("symbol").toString() == "next") {
                qCritical() << "FAIL a drag ignores frame stepping" << before << heldAt << panel->property("gesture") << feedback->property("symbol");
                return false;
            }
            qInfo("PASS a drag ignores frame stepping");
            if (!until("dragging pauses playback and ignores play", [&] { return enginePaused() && player.paused; })) return false;
            release(5.5);
            if (!until("releasing resumes playback", [&] { return !enginePaused() && !player.paused && player.audioDelay < -.4; })) return false;
            press(6.);
            move(5.5, Qt::AltModifier);
            if (!escape()) return false;
            release(5.5);
            if (!until("Escape resumes playback too", [&] { return !enginePaused() && !player.paused; })) return false;
            auto *clipEditor = qobject_cast<ClipExport *>(qmlContext(&root)->contextProperty("clips").value<QObject *>());
            press(6.);
            move(5.5, Qt::AltModifier);
            clipEditor->toggle();
            if (!clipEditor->isEditing() || panel->property("gesture").toBool() || !player.paused) {
                qCritical("FAIL opening the clip editor ends the drag and pauses playback");
                return false;
            }
            // mpv follows a moment later. Reaching the end of the file would pause it anyway, so don't wait for that.
            if (!until("opening the clip editor during a drag leaves playback paused", [&] {
                return enginePaused() && player.paused && player.position < 11;
            }, nullptr, 1000)) return false;
            release(5.5);
            if (!audioSync() || !until("audio sync returns after the clip editor", [&] { return panel->opacity() == 1; })) return false;
            if (player.paused) player.togglePause();
            player.togglePause();
            player.setDelay(true, -.7);
            press(5., Qt::ShiftModifier);
            move(5.3, Qt::ShiftModifier | Qt::AltModifier);
            release(5.3);
            if (!until("a paired edit precedes a track change", [&] {
                return offsetIs(-.4) && std::abs(player.timing().offset - .8) < .001;
            })) return false;

            player.chooseTrack(true, player.audioTracks.last().toMap()["trackId"].toInt());
            if (!until("another track shows its own sounds and offset", [&] {
                return offsetIs(0) && soundAt(*audioWave, 3.1) && soundAt(*audioWave, 8.1) && !soundAt(*audioWave, 6.4);
            })) return false;
            click(undoShift, .5);
            if (!until("the subtitle half of a paired edit survives switching audio tracks", [&] {
                return offsetIs(0) && std::abs(player.timing().offset - .5) < .001;
            })) return false;
            click(undoShift, .5);
            if (!until("switching audio tracks discards only the old audio edits", [&] {
                return offsetIs(0) && !sync->adjusted();
            })) return false;
            player.chooseTrack(true, player.audioTracks.first().toMap()["trackId"].toInt());
            if (!until("the first track returns with its offset", [&] { return offsetIs(-.4) && soundAt(*audioWave, 6.); })) return false;

            // Pan while zoomed in, then drag past the edge.
            player.setDelay(true, 0);
            {
                const auto point = at(6.);
                QWheelEvent zoom(point, window.mapToGlobal(point), {}, {0, 1200}, Qt::NoButton, Qt::ControlModifier, Qt::NoScrollPhase, false);
                QCoreApplication::sendEvent(&window, &zoom);
                QWheelEvent pan(point, window.mapToGlobal(point), {}, {0, -300}, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
                QCoreApplication::sendEvent(&window, &pan);
            }
            const double span = panel->property("span").toDouble(), origin = panel->property("origin").toDouble();
            if (!until("zoomed audio is ready", [&] { return span < 5 && audioWave->status().isEmpty(); })) return false;
            press(origin + span - .1);
            move(origin - span, Qt::AltModifier);
            if (std::abs(panel->property("dragTime").toDouble() + span) > .001) {
                qCritical() << "FAIL a drag stops after one visible range" << panel->property("dragTime") << span;
                return false;
            }
            if (!escape()) return false;
            release(origin);

            for (const QSize &size : {QSize(1120, 330), QSize(420, 600), QSize(320, 200)}) {
                window.resize(size);
                if (!until("both offsets and Reset fit a small window", [&] {
                    for (const char *name : {"audioSyncOffset", "subtitleSyncOffset", "syncReset"}) {
                        auto *control = item(name);
                        if (!control->isVisible() || control->mapToScene({control->width(), 0}).x() > window.width()) return false;
                    }
                    return panel->opacity() == 1 && undoShift->isVisible() && item("audioSyncOffset")->isVisible() && item("subtitleSyncOffset")->isVisible()
                        && (!item("syncOpenSearch")->isVisible() || item("syncReset")->mapToScene({item("syncReset")->width(), 0}).x()
                            < item("syncOpenSearch")->mapToScene({}).x());
                })) return false;
                if (!output.isEmpty()) capture().save(output + QString(".audio-sync-%1x%2.png").arg(size.width()).arg(size.height()));
            }
            window.resize(1120, 740);

            const auto pausedAt = player.position;
            const auto sameView = [&] {
                return panel->opacity() == 1 && window.activeFocusItem() == plot &&
                    panel->property("span").toDouble() == span && panel->property("origin").toDouble() == origin &&
                    std::abs(player.position - pausedAt) < .01;
            };
            if (!QMetaObject::invokeMethod(&root, "toggleVisualSync") || !until("subtitle command keeps the frame and zoomed audio timeline", [&] {
                return sameView() && root.property("visualSyncOpen").toBool();
            })) return false;
            if (!audioSync() || !until("audio command keeps the frame and zoomed subtitle timeline", [&] {
                return sameView() && root.property("audioSyncOpen").toBool();
            })) return false;
            clipEditor->toggle();
            if (!until("clip export replaces audio sync", [&] { return clipEditor->isEditing() && !panel->isVisible(); })) return false;
            if (!audioSync() || !until("audio sync replaces clip export", [&] { return panel->opacity() == 1 && !clipEditor->isEditing(); })) return false;
            auto *shellObject = qmlContext(&root)->contextProperty("shell").value<QObject *>();
            QMetaObject::invokeMethod(shellObject, "toggleFullscreen");
            if (!until("audio sync stays open in fullscreen with the controls visible", [&] {
                return root.property("fullscreen").toBool() && panel->opacity() == 1 && rail->isVisible() && !root.property("autoHide").toBool();
            })) return false;
            if (!escape() || !until("Escape closes audio sync before leaving fullscreen", [&] {
                return !panel->isVisible() && root.property("fullscreen").toBool();
            })) return false;
            if (!escape() || !until("the next Escape leaves fullscreen", [&] { return !root.property("fullscreen").toBool(); })) return false;
            if (!audioSync() || !until("audio sync reopens in a window", [&] { return panel->opacity() == 1; })) return false;
            QMetaObject::invokeMethod(shellObject, "toggleCompact");
            if (!until("picture in picture closes audio sync", [&] {
                return root.property("compact").toBool() && !panel->isVisible() && !root.property("canSyncAudio").toBool();
            })) return false;
            QMetaObject::invokeMethod(shellObject, "toggleCompact");
            if (!until("leaving picture in picture allows audio sync", [&] { return root.property("canSyncAudio").toBool(); })) return false;
            if (!audioSync() || !until("audio sync opens after picture in picture", [&] { return panel->opacity() == 1; })) return false;
            if (!toggle("toggleVisualSync", "Ctrl+S") || !until("the shared shortcut closes sync with audio selected", [&] { return !panel->isVisible() && window.activeFocusItem() == video; })) return false;

            if (!openSubtitleMenu() || !until("Subtitles offers one sync command", [&] {
                return item("menuVisualSync")->isEnabled() && !item("menuAudioSync");
            })) return false;
            click(item("menuVisualSync"), .5);
            if (!until("the context menu opens the sync panel", [&] { return panel->opacity() == 1 && root.property("visualSyncOpen").toBool(); })) return false;
            if (!focusStays("the timeline keeps focus after the context menu closes")) return false;
            if (!escape() || !until("the sync panel closes again", [&] { return !panel->isVisible(); })) return false;
            click(item("audioButton"), .5);
            if (!until("the audio menu offers audio sync", [&] { return item("openAudioSync") && item("openAudioSync")->isVisible(); })) return false;
            click(item("openAudioSync"), .5);
            if (!until("the audio menu opens audio sync", [&] { return panel->opacity() == 1; })) return false;
            if (!focusStays("the timeline keeps focus after the audio menu closes")) return false;
            player.open(QFileInfo(originalFile).dir().filePath("Sync/Late.mkv"));
            if (!until("file with late audio opens", [&] { return player.loaded && player.title == "Late.mkv" && player.audioTracks.size() == 1; })) return false;
            if (!player.paused) player.togglePause();
            player.seek(6.);
            if (!audioSync() || !until("audio that starts late is drawn where it plays", [&] {
                return panel->opacity() == 1 && std::abs(player.position - 6.) < .01 && soundAt(*audioWave, 6.4) && !soundAt(*audioWave, 6.);
            })) return false;
            press(6.4);
            move(6.2);
            move(5.95);
            release(5.95);
            if (!until("a late sound snaps to the picture it belongs to", [&] { return offsetIs(-.4) && soundAt(*audioWave, 6.); })) return false;
            if (!undoKey() || !until("Undo works without subtitles and stops at the file boundary", [&] {
                return offsetIs(0) && !sync->canUndo();
            })) return false;
            player.open(QFileInfo(originalFile).dir().filePath("Sync/Switch.ts"));
            if (!until("a recording that switches to 5.1 opens", [&] { return player.loaded && player.title == "Switch.ts" && player.audioTracks.size() == 1; })) return false;
            if (!player.paused) player.togglePause();
            if (!audioSync() || !until("sounds keep their times across a late start and a layout change", [&] {
                return panel->opacity() == 1 && soundAt(*audioWave, 2.4) && soundAt(*audioWave, 6.4) && soundAt(*audioWave, 9.4);
            })) return false;
            player.open(QFileInfo(originalFile).dir().filePath("Sync/Bursts.mkv"));
            if (!until("the first file returns", [&] { return player.loaded && player.title == "Bursts.mkv" && player.audioTracks.size() == 2; })) return false;
            player.setDelay(true, -.4);
            player.open(QFileInfo(originalFile).dir().filePath("Sync/Silent.mkv"));
            if (!until("another file closes audio sync", [&] { return player.loaded && player.title == "Silent.mkv" && !panel->isVisible() && !player.subtitleTracks.isEmpty(); })) return false;
            if (!player.paused) player.togglePause();
            rightClickViewport();
            if (!until("a video without audio hides the Equalizer submenu", [&] {
                return menu->property("opened").toBool() && !item("menuEqualizer")->isEnabled() && !item("menuEqualizer")->isVisible();
            })) return false;
            keyPress(Qt::Key_Escape);
            if (!until("the silent video's menu closes", [&] { return !menu->property("visible").toBool(); })) return false;
            player.chooseTrack(false, player.subtitleTracks.first().toMap()["trackId"].toInt());
            if (!audioSync() || !until("a silent video shows subtitles and disables audio adjustments", [&] {
                return panel->opacity() == 1 && item("audioSyncStatus")->isVisible() && audioWave->status().startsWith("Choose an audio track") &&
                    !item("audioSyncOffset")->isEnabled() && !item("syncReset")->isEnabled() && secondLine();
            })) return false;
            dragSubtitle();
            if (!until("a cue can be dragged without an audio track", [&] {
                return std::abs(player.timing().offset - .2) < .001 && item("syncReset")->isEnabled();
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".audio-sync-none.png");
            player.open(QFileInfo(originalFile).dir().filePath("Season 2/Audio only.m4a"));
            if (!until("an audio-only file closes audio sync and disables it", [&] {
                return player.loaded && !player.hasVideo && !panel->isVisible() && !root.property("audioSyncOpen").toBool() &&
                    !root.property("canSyncAudio").toBool();
            })) return false;
            player.open(QFileInfo(originalFile).dir().filePath("Sync/Long.mkv"));
            if (!until("long file opens", [&] { return player.loaded && player.title == "Long.mkv" && player.audioTracks.size() == 1; })) return false;
            // Pan toward the tone at 100 s while the first range, from 105 s, is still decoding.
            // Decoding can finish between two looks at the status, so pan as soon as it's announced.
            {
                bool announced = false, panned = false;
                QObject watch;
                QObject::connect(audioWave, &AudioWaveform::changed, &watch, [&] {
                    if (announced || !audioWave->status().startsWith("Reading")) return;
                    announced = true;
                    QTimer::singleShot(0, &watch, [&] {
                        if (!audioWave->status().startsWith("Reading")) return;
                        audioWave->waveform(108, 10);
                        panned = true;
                    });
                });
                audioWave->waveform(120, 10);
                if (!until("a distant section starts decoding", [&] { return panned; })) return false;
            }
            if (!until("panning during a decode still loads a full range beside the view", [&] { return soundAt(*audioWave, 100.); })) return false;
            audioWave->stop();
            player.open(QFileInfo(originalFile).dir().filePath("Sync/Ahead.mkv"));
            if (!until("a file that stores its sound ahead of the picture opens", [&] {
                return player.loaded && player.title == "Ahead.mkv" && player.audioTracks.size() == 1;
            })) return false;
            audioWave->waveform(107, 10);
            if (!until("sound stored ahead of its picture is drawn", [&] { return soundAt(*audioWave, 112.) && audioWave->status().isEmpty(); })) return false;
            audioWave->stop();
            {
                struct Starts final : QObject {
                    int count = 0;
                    bool eventFilter(QObject *, QEvent *event) override {
                        count += event->type() == QEvent::ChildAdded;
                        return false;
                    }
                } starts; // Of FFmpeg.
                audioWave->installEventFilter(&starts);
                player.open(QFileInfo(originalFile).dir().filePath("Sync/Gap.mkv"));
                if (!until("a file with a gap in its sound opens", [&] { return player.loaded && player.title == "Gap.mkv" && player.audioTracks.size() == 1; })) return false;
                audioWave->waveform(95, 10);
                // The view, the same from further back in case its sound is stored there, and what precedes it.
                if (!until("a gap in the sound is drawn silent", [&] {
                    const auto *reader = audioWave->findChild<MediaProcess *>();
                    return starts.count >= 3 && (!reader || reader->state() == QProcess::NotRunning) && audioWave->ready() && audioWave->status().isEmpty();
                })) return false;
                QElapsedTimer moving;
                moving.start();
                if (!until("the view moves over the gap", [&] {
                    audioWave->waveform(95 + moving.elapsed() / 1000., 10);
                    return starts.count > 3 || moving.elapsed() > 1500;
                }) || starts.count != 3) {
                    qCritical() << "FAIL a gap isn't read again when the view moves" << starts.count;
                    return false;
                }
                qInfo("PASS a gap isn't read again when the view moves");
                audioWave->stop();
                starts.count = 0;
                player.open(QFileInfo(originalFile).dir().filePath("Sync/Damaged.mkv"));
                if (!until("damaged file opens", [&] { return player.loaded && player.title == "Damaged.mkv" && player.audioTracks.size() == 1; })) return false;
                audioWave->waveform(95, 10);
                if (!until("the readable part of a damaged file is drawn", [&] {
                    return soundAt(*audioWave, 100.) && audioWave->status().isEmpty();
                })) {
                    // Whether FFmpeg never started, still runs, failed or found only silence.
                    const auto *reader = audioWave->findChild<MediaProcess *>();
                    double loudest = 0;
                    for (const auto &value : audioWave->peaks(95, 10, 1000)) loudest = qMax(loudest, value.toDouble());
                    qCritical() << "The waveform says" << audioWave->status() << "ready" << audioWave->ready() << "loudest" << loudest
                                << "FFmpeg starts" << starts.count << "running" << (reader && reader->state() != QProcess::NotRunning);
                    return false;
                }
                const auto unread = [&] { return audioWave->status().startsWith("No audio waveform"); };
                audioWave->waveform(150, 10);
                if (!until("sound that can't be decoded is reported", unread)) return false;
                QElapsedTimer since;
                since.start();
                const int before = starts.count;
                bool steady = true;
                // The view follows the video, and each movement asks for the sound again.
                const auto follow = [&] {
                    audioWave->waveform(150 + since.elapsed() / 1000., 10);
                    steady &= unread();
                };
                if (!until("the view moves over a damaged part", [&] {
                    follow();
                    return !steady || starts.count > before || since.elapsed() > 1500;
                }) || !steady || starts.count > before) {
                    qCritical() << "FAIL a damaged part isn't read again right away" << steady << starts.count - before << audioWave->status();
                    return false;
                }
                qInfo("PASS a damaged part isn't read again right away");
                if (!until("a damaged part is tried again later without changing the message", [&] {
                    follow();
                    return starts.count > before;
                }) || !steady) return false;
                audioWave->waveform(95, 10);
                if (!soundAt(*audioWave, 100.) || !audioWave->status().isEmpty()) {
                    qCritical("FAIL the readable part of a damaged file is still drawn");
                    return false;
                }
                qInfo("PASS the readable part of a damaged file is still drawn");
                audioWave->stop();
            }
            {
                const auto level = [&] { return item("audioVisualizer")->property("level").toFloat(); };
                player.open(QFileInfo(originalFile).dir().filePath("Dropout/Stream.m4a"));
                if (!until("a recording with a gap drives the visualizer", [&] {
                    return player.loaded && player.title == "Stream.m4a" && item("audioVisualizer") && level() > .1f;
                })) return false;
                player.seek(6.);
                bool early = false;
                if (!until("the visualizer stays in time with the sound after the gap", [&] {
                    // The first frames after the seek still show the tone before it.
                    if (player.position < 6.2) return false;
                    early |= player.position < 7.7 && level() > .1f;
                    return player.position > 7.9 && level() > .1f && !early;
                })) return false;
            }
            player.open(QFileInfo(originalFile).dir().filePath("Sync/Bursts.mkv"));
            if (!until("reopening the file restores its audio offset", [&] {
                return player.loaded && player.hasVideo && std::abs(player.audioDelay + .4) < .001 && std::abs(engineDelay() + .4) < .001;
            })) return false;
        }
