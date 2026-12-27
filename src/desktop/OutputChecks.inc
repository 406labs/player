        {
            // The only sound output goes away and comes back. mpv's file writer stands in for it: it fails
            // while its folder is missing. Its output is untimed, so songs stay paused or are left early.

            // If mpv gets stuck in a sound output, this thread waits for it and until() never gives up.
            struct TimeLimit {
                std::mutex mutex;
                std::condition_variable finished;
                bool done = false;
                std::thread watch{[this] {
                    std::unique_lock lock(mutex);
                    if (finished.wait_for(lock, std::chrono::minutes(2), [this] { return done; })) return;
                    qCritical("FAIL the sound output checks took over two minutes. The one after the last PASS is stuck, "
                              "probably because mpv is still opening or closing a sound output.");
                    std::_Exit(1);
                }};
                ~TimeLimit() {
                    {
                        const std::lock_guard lock(mutex);
                        done = true;
                    }
                    finished.notify_one();
                    watch.join();
                }
            } timeLimit;
            const QDir folder(QFileInfo(originalFile).dir().filePath("Output"));
            const auto text = [](mpv_handle *mpv, const char *name) {
                char *value = mpv_get_property_string(mpv, name);
                const QByteArray copy(value);
                mpv_free(value);
                return copy;
            };
            QTemporaryDir sink;
            if (!sink.isValid()) return false;
            const auto target = [&](bool present) {
                const auto path = sink.filePath(present ? "sound.wav" : "missing/sound.wav").toUtf8();
                for (auto *mpv : player.handles()) mpv_set_property_string(mpv, "ao-pcm-file", path.constData());
            };
            const auto disconnect = [&](bool blending = false) {
                target(false);
                // Setting the driver makes mpv open the output again, as it does when a device goes away.
                for (auto *mpv : player.handles()) {
                    mpv_set_property_string(mpv, "ao", "null");
                    mpv_set_property_string(mpv, "ao", "pcm");
                }
                // The writer may have taken all the sound there was. A seek brings it back, but ends a blend.
                if (!blending) player.seek(player.position);
            };
            auto *devices = player.findChild<QTimer *>("outputDevices");
            auto *banner = item("errorBanner");
            auto *close = item("dismissError");
            if (!devices || !banner || !close) return false;
            const auto connectOutput = [&] { target(true); devices->start(); };
            // Unlike the writer, this one keeps time.
            const auto headlessOutput = [&] {
                for (auto *mpv : player.handles()) mpv_set_property_string(mpv, "ao", "null");
            };
            const auto driver = [&] { return text(player.handle(), "current-ao"); };
            const auto told = [&] {
                return banner->isVisible() && banner->property("notice").toString().contains("no sound output") && player.error.isEmpty();
            };
            const auto wait = [&](int milliseconds) {
                QElapsedTimer waited;
                waited.start();
                return until("a moment passes", [&] { return waited.elapsed() > milliseconds; });
            };
            const auto play = [&](const char *name, double from) {
                player.openAt(folder.filePath(name), from);
                return until("a file for the sound output plays", [&] {
                    return player.loaded && player.title == QFileInfo(name).fileName() && player.position >= from;
                });
            };

            player.setAudioPolicy("never");
            if (!play("Video.mkv", 0) || !until("a headless run plays without the notice", [&] {
                return player.position > 1 && driver() == "null";
            }) || banner->isVisible()) return false;
            const auto track = text(player.handle(), "aid");
            disconnect();
            if (!until("a video plays on and says there's no sound output", [&] {
                return told() && !player.paused && driver() == "null" && text(player.handle(), "aid") == track;
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".no-output.png");
            click(close, .5);
            if (!until("the notice can be dismissed", [&] { return !banner->isVisible(); })) return false;
            devices->start();
            if (!wait(1500)) return false;
            if (banner->isVisible() || driver() != "null" || player.paused) {
                qCritical("FAIL a dismissed notice stays away while there's still no output");
                return false;
            }
            const double before = player.position;
            connectOutput();
            if (!until("the sound comes back with the output", [&] {
                return driver() == "pcm" && text(player.handle(), "aid") == track && !player.paused && player.position > before;
            // mpv can switch while a slow frame draws. Player has to hear of it before the next loss.
            }) || !wait(500)) return false;
            disconnect();
            if (!until("another loss is announced again", told)) return false;
            connectOutput();
            if (!until("the notice leaves with the output's return", [&] { return driver() == "pcm" && !banner->isVisible(); })) return false;

            player.togglePause();
            disconnect();
            if (!until("an output lost while paused is announced", [&] { return told() && player.paused; })) return false;
            connectOutput();
            if (!until("an output returns while paused", [&] {
                return driver() == "pcm" && player.paused && !banner->isVisible();
            })) return false;
            disconnect();
            if (!until("the output is lost before another file", told)) return false;
            if (!play("Silent.mkv", 0) || !until("a video without sound doesn't mention the output", [&] {
                return player.position > 1.5 && !player.paused && !banner->isVisible();
            })) return false;
            if (!play("Video.mkv", 0) || !until("an output missing when a video opens is announced", [&] {
                return told() && !player.paused && text(player.handle(), "aid") == track;
            })) return false;
            connectOutput();
            if (!until("a video opened without an output gets its sound", [&] {
                return driver() == "pcm" && !banner->isVisible() && !player.paused;
            })) return false;

            disconnect();
            if (!play("1.flac", 5) || !until("a song waits for a sound output where it was", [&] {
                return told() && player.paused && player.audioOnly() && std::abs(player.position - 5) < .3;
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".no-output-song.png");
            click(close, .5);
            if (!until("a song's notice can be dismissed", [&] { return !banner->isVisible(); })) return false;
            player.togglePause();
            if (!until("a song that still has no output pauses again", [&] { return !player.paused; }) ||
                !until("a song keeps its place when play finds no output", [&] {
                    return told() && player.paused && std::abs(player.position - 5) < .3;
                })) return false;
            connectOutput();
            if (!until("a song stays paused when the output returns", [&] {
                return driver() == "pcm" && player.paused && !banner->isVisible();
            }) || !wait(500) || !player.paused) return false;
            player.togglePause();
            if (!until("a song plays on once asked", [&] { return player.position > 5.5; })) return false;
            // Play finds an output that came back without a word. The writer would end a song before
            // Player hears of it, but a picture keeps time.
            headlessOutput();
            if (!play("Video.mkv", 5)) return false;
            player.togglePause();
            disconnect();
            if (!until("a paused video loses its output", told)) return false;
            const double resumed = player.position;
            target(true);
            player.togglePause();
            if (!until("play finds the returned output", [&] {
                return driver() == "pcm" && !banner->isVisible() && !player.paused && player.position > resumed + .3;
            })) return false;

            // Playback that starts right after a seek must not let out any sound from before it.
            for (int i = 0; i < 5; ++i) {
                headlessOutput();
                if (!play("Order.mkv", 3.5)) return false;
                player.togglePause();
                if (!until("playback pauses inside the sound", [&] { return player.paused && player.position < 4.5 && driver() == "null"; })) return false;
                const auto path = sink.filePath(QString("order%1.wav").arg(i));
                mpv_set_property_string(player.handle(), "ao-pcm-file", path.toUtf8().constData());
                mpv_set_property_string(player.handle(), "ao", "pcm");
                if (!until("the recording is ready", [&] { return driver() == "pcm" && player.paused; }) || !wait(200)) return false;
                player.seek(6);
                player.togglePause();
                QThread::msleep(200);
                if (!until("playback goes on after the seek", [&] { return !player.paused && player.position > 6.5; })) return false;
                headlessOutput();
                // The file writer takes sound as fast as it comes, so near the end mpv may have nothing
                // left to play and never open the null output. The recording is closed once pcm is gone.
                if (!until("the recording ends", [&] { return driver() != "pcm"; })) return false;
                QFile recording(path);
                const auto sound = recording.open(QIODevice::ReadOnly) ? recording.readAll() : QByteArray();
                const auto start = sound.indexOf("data") + 8;
                const auto count = (sound.size() - start) / qsizetype(sizeof(float));
                float peak = 0;
                for (qsizetype j = 0; j < count; ++j) {
                    float sample;
                    std::memcpy(&sample, sound.constData() + start + j * qsizetype(sizeof(float)), sizeof(float));
                    peak = std::max(peak, std::abs(sample));
                }
                if (start < 8 || count < 10000 || peak > .01) {
                    qCritical("FAIL only sound from after a seek is played: %lld samples, peak %.3f", qlonglong(count), double(peak));
                    return false;
                }
            }
            qInfo("PASS only sound from after a seek is played");

            headlessOutput();
            auto *prefs = qmlContext(&root)->contextProperty("prefs").value<QObject *>();
            player.setAudioPolicy("always");
            prefs->setProperty("crossfade", 6);
            if (!play("1.flac", 12) || !until("two songs blend before the output goes away", [&] {
                return player.title == "2.flac" && player.audibleHandles().size() == 2;
            })) return false;
            disconnect(true);
            if (!until("losing the output in a blend pauses the new song near its start", [&] {
                return told() && player.paused && player.title == "2.flac" && player.position < 3 && player.audibleHandles().size() == 1;
            })) return false;
            headlessOutput();
            if (!until("the output returns after a blend", [&] { return !banner->isVisible(); })) return false;
            player.togglePause();
            if (!until("the new song plays on alone at full level", [&] {
                return !player.paused && player.position > 4 && !text(player.handle(), "af").contains("fade");
            })) return false;
            player.setAudioPolicy("ask");
            prefs->setProperty("crossfade", 0);
        }
