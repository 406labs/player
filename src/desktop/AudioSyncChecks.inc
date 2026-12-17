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
            auto *subtitles = item("visualSync");
            if (!toggle("toggleVisualSync", "Ctrl+S") || !until("visual subtitle sync draws each sound where it plays", [&] {
                return subtitles->opacity() == 1 && sync->rows().size() == 2 && std::abs(player.position - 6.) < .01 &&
                    soundAt(*sync, 2.4) && soundAt(*sync, 6.4) && soundAt(*sync, 9.4);
            })) return false;
            player.setDelay(true, .2);
            if (!soundAt(*sync, 2.6) || !soundAt(*sync, 6.6) || soundAt(*sync, 6.4) || !sync->waveformStatus().isEmpty()) {
                qCritical("FAIL subtitle waveform moves with the audio offset without decoding again");
                return false;
            }
            qInfo("PASS subtitle waveform moves with the audio offset without decoding again");
            player.setDelay(true, 0);
            auto *lines = item("subtitleTimeline");
            const auto secondLine = [&]() -> QQuickItem * {
                for (auto *child : lines->childItems())
                    if (child->objectName() == "waveformCue" && child->property("modelData").toMap()["index"].toInt() == 1) return child;
                return nullptr;
            };
            if (!until("subtitle waveform returns with the offset", [&] { return soundAt(*sync, 6.4) && secondLine(); })) return false;
            {
                auto *line = secondLine();
                const auto from = line->mapToScene(line->boundingRect().center());
                const auto to = from + QPointF(.25 * lines->width() / subtitles->property("span").toDouble(), 0);
                mouse(from, QEvent::MouseButtonPress, Qt::LeftButton);
                mouse(to, QEvent::MouseMove, Qt::LeftButton);
                mouse(to, QEvent::MouseButtonRelease, Qt::NoButton);
            }
            if (!until("a subtitle line snaps to the start of a sound", [&] {
                return std::abs(player.timing().offset - .3) < .011;
            })) return false;
            sync->undo();
            if (!toggle("toggleVisualSync", "Ctrl+S") || !until("visual subtitle sync closes", [&] { return !subtitles->isVisible(); })) return false;

            auto *audioWave = qobject_cast<AudioWaveform *>(qmlContext(&root)->contextProperty("audioWave").value<QObject *>());
            auto *panel = item("audioSync");
            auto *plot = item("audioTimeline");
            if (!audioWave || !panel || !plot) return false;
            const auto engineDelay = [&] {
                double value = 99;
                mpv_get_property(player.handle(), "audio-delay", MPV_FORMAT_DOUBLE, &value);
                return value;
            };
            const auto offsetIs = [&](double value) {
                return std::abs(player.audioDelay - value) < .001 && std::abs(engineDelay() - value) < .001 &&
                    std::abs(panel->property("offset").toDouble() - value) < .001 && !panel->property("gesture").toBool();
            };
            const auto enginePaused = [&] {
                int paused = 0;
                mpv_get_property(player.handle(), "pause", MPV_FORMAT_FLAG, &paused);
                return bool(paused);
            };
            const auto at = [&](double time) {
                return plot->mapToScene({(time - panel->property("origin").toDouble()) * plot->width() /
                                         panel->property("span").toDouble(), plot->height() / 2});
            };
            const auto press = [&](double time) { mouse(at(time), QEvent::MouseButtonPress, Qt::LeftButton); };
            const auto move = [&](double time, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
                mouse(at(time), QEvent::MouseMove, Qt::LeftButton, modifiers);
            };
            const auto release = [&](double time) { mouse(at(time), QEvent::MouseButtonRelease, Qt::NoButton); };
            const auto audioSync = [&] { return toggle("toggleAudioSync", "Ctrl+Shift+S"); };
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
            if (window.activeFocusItem() != plot || !keyPress(Qt::Key_Right) || !offsetIs(.1) || std::abs(player.position - 6.) > .01) {
                qCritical() << "FAIL arrow keys adjust audio as soon as the panel opens" << window.activeFocusItem() << player.audioDelay << player.position;
                return false;
            }
            qInfo("PASS arrow keys adjust audio as soon as the panel opens");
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
            const int picture = frameCode(video);
            press(6.4);
            move(6.2);
            move(5.95);
            if (!panel->property("gesture").toBool() || std::abs(panel->property("offset").toDouble() + .4) > .001 || engineDelay() != 0) {
                qCritical() << "FAIL dragging previews the snapped offset without applying it" << panel->property("offset");
                return false;
            }
            if (!output.isEmpty()) capture().save(output + ".audio-sync-drag.png");
            player.togglePause();
            release(5.95);
            if (!until("releasing a sound on the line applies its offset and keeps the picture", [&] {
                return offsetIs(-.4) && soundAt(*audioWave, 6.) && audioWave->status().isEmpty() && enginePaused() && player.paused
                    && frameCode(video) == picture && std::abs(player.position - 6.) < .01;
            })) return false;
            if (!until("moving the audio leaves subtitle timing alone", [&] {
                return std::abs(player.timing().offset - .5) < .001;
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

            if (!keyPress(Qt::Key_Left) || !offsetIs(-.1) || !keyPress(Qt::Key_Right, Qt::ShiftModifier) || !offsetIs(-.09)) {
                qCritical() << "FAIL arrow keys adjust audio by 0.1 and 0.01 seconds" << player.audioDelay;
                return false;
            }
            click(item("audioSyncLaterFine"), .5);
            if (!until("the fine step moves audio by 0.01 seconds", [&] { return offsetIs(-.08); })) return false;
            click(item("audioSyncReset"), .5);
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
            // Check at once. Reaching the end of the file would pause it anyway.
            if (!clipEditor->isEditing() || panel->property("gesture").toBool() || !enginePaused() || !player.paused) {
                qCritical("FAIL opening the clip editor during a drag leaves playback paused");
                return false;
            }
            qInfo("PASS opening the clip editor during a drag leaves playback paused");
            release(5.5);
            if (!audioSync() || !until("audio sync returns after the clip editor", [&] { return panel->opacity() == 1; })) return false;
            if (player.paused) player.togglePause();
            player.togglePause();
            player.setDelay(true, -.4);

            player.chooseTrack(true, player.audioTracks.last().toMap()["trackId"].toInt());
            if (!until("another track shows its own sounds and offset", [&] {
                return offsetIs(0) && soundAt(*audioWave, 3.1) && soundAt(*audioWave, 8.1) && !soundAt(*audioWave, 6.4);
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
                if (!until("the offset, steps and Reset fit a small window", [&] {
                    for (const char *name : {"audioSyncEarlier", "audioSyncLaterFine", "audioSyncReset"}) {
                        auto *control = item(name);
                        if (!control->isVisible() || control->mapToScene({control->width(), 0}).x() > window.width()) return false;
                    }
                    const bool low = panel->height() < 165;
                    auto *value = item(low ? "audioSyncShortOffset" : "audioSyncOffset");
                    return panel->opacity() == 1 && value->isVisible() && value->mapToScene({0, 0}).x() >= 0;
                })) return false;
                if (!output.isEmpty()) capture().save(output + QString(".audio-sync-%1x%2.png").arg(size.width()).arg(size.height()));
            }
            window.resize(1120, 740);

            if (!toggle("toggleVisualSync", "Ctrl+S") || !until("visual subtitle sync replaces audio sync", [&] {
                return subtitles->opacity() == 1 && !panel->isVisible() && !root.property("audioSyncOpen").toBool();
            })) return false;
            if (!audioSync() || !until("audio sync replaces visual subtitle sync", [&] {
                return panel->opacity() == 1 && !subtitles->isVisible();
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
            if (!escape() || !until("Escape closes audio sync", [&] { return !panel->isVisible() && window.activeFocusItem() == video; })) return false;

            for (auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
                const auto point = video->mapToScene(video->boundingRect().center());
                QMouseEvent event(type, point, point, window.mapToGlobal(point), Qt::RightButton,
                                  type == QEvent::MouseButtonPress ? Qt::RightButton : Qt::NoButton, Qt::NoModifier);
                QCoreApplication::sendEvent(&window, &event);
            }
            if (!until("the context menu offers audio sync", [&] { return item("menuAudioSync") && item("menuAudioSync")->isEnabled(); })) return false;
            click(item("menuAudioSync"), .5);
            if (!until("the context menu opens audio sync", [&] { return panel->opacity() == 1 && root.property("audioSyncOpen").toBool(); })) return false;
            if (!focusStays("the timeline keeps focus after the context menu closes")) return false;
            if (!escape() || !until("audio sync closes again", [&] { return !panel->isVisible(); })) return false;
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
            player.open(QFileInfo(originalFile).dir().filePath("Sync/Bursts.mkv"));
            if (!until("the first file returns", [&] { return player.loaded && player.title == "Bursts.mkv" && player.audioTracks.size() == 2; })) return false;
            player.setDelay(true, -.4);
            player.open(QFileInfo(originalFile).dir().filePath("Sync/Silent.mkv"));
            if (!until("another file closes audio sync", [&] { return player.loaded && player.title == "Silent.mkv" && !panel->isVisible(); })) return false;
            if (!audioSync() || !until("a video without audio explains why nothing can move", [&] {
                return panel->opacity() == 1 && item("audioSyncStatus")->isVisible() && audioWave->status().startsWith("Choose an audio track") &&
                    !item("audioSyncEarlier")->isEnabled() && !item("audioSyncReset")->isEnabled();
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
            audioWave->waveform(120, 10);
            if (!until("a distant section starts decoding", [&] { return audioWave->status().startsWith("Reading"); })) return false;
            audioWave->waveform(108, 10);
            if (!until("panning during a decode still loads a full range beside the view", [&] { return soundAt(*audioWave, 100.); })) return false;
            audioWave->stop();
            player.open(QFileInfo(originalFile).dir().filePath("Sync/Bursts.mkv"));
            if (!until("reopening the file restores its audio offset", [&] {
                return player.loaded && player.hasVideo && std::abs(player.audioDelay + .4) < .001 && std::abs(engineDelay() + .4) < .001;
            })) return false;
        }
