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
        }
