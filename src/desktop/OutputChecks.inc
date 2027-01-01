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
            const auto enginePaused = [&] {
                int flag = 0;
                return mpv_get_property(player.handle(), "pause", MPV_FORMAT_FLAG, &flag) >= 0 && flag;
            };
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
            // mpv takes every request that waits before it starts a seek. Holding its thread makes the
            // seek and the start wait together, and then gives any old sound time to come out.
            struct Hold {
                QSemaphore reached, released;
                std::atomic<bool> armed = false;
                mpv_handle *client;
                explicit Hold(mpv_handle *mpv) : client(mpv_create_client(mpv, "hold")) {
                    for (int event = MPV_EVENT_START_FILE; event <= MPV_EVENT_HOOK; ++event)
                        mpv_request_event(client, mpv_event_id(event), event == MPV_EVENT_GET_PROPERTY_REPLY);
                    // mpv calls this from its own thread when it answers.
                    mpv_set_wakeup_callback(client, [](void *context) {
                        auto *hold = static_cast<Hold *>(context);
                        if (!hold->armed.exchange(false)) return;
                        hold->reached.release();
                        hold->released.tryAcquire(1, 5000);
                    }, this);
                    while (mpv_wait_event(client, 0)->event_id != MPV_EVENT_NONE) {}
                }
                ~Hold() {
                    released.release();
                    // This waits for a call that is still running.
                    mpv_set_wakeup_callback(client, nullptr, nullptr);
                    mpv_destroy(client);
                }
                void request() {
                    armed = true;
                    mpv_get_property_async(client, 0, "pause", MPV_FORMAT_FLAG);
                }
                bool wait() { return reached.tryAcquire(1, 5000); }
            };
            for (int i = 0; i < 5; ++i) {
                headlessOutput();
                if (!play("Order.mkv", 3.5)) return false;
                player.togglePause();
                if (!until("playback pauses inside the sound", [&] { return player.paused && player.position < 4.5 && driver() == "null"; })) return false;
                const auto path = sink.filePath(QString("order%1.wav").arg(i));
                mpv_set_property_string(player.handle(), "ao-pcm-file", path.toUtf8().constData());
                mpv_set_property_string(player.handle(), "ao", "pcm");
                if (!until("the recording is ready", [&] { return driver() == "pcm" && player.paused; })) return false;
                // Changing the output drops some sound. A seek inside the tone has mpv ready to play it.
                const double inside = (player.position < 3.9 ? 4.2 : 3.3) + i * .1;
                player.seek(inside);
                const auto readyAt = [&](double expected) {
                    int seeking = 1;
                    double time = 0;
                    return mpv_get_property(player.handle(), "seeking", MPV_FORMAT_FLAG, &seeking) >= 0 && !seeking &&
                        mpv_get_property(player.handle(), "time-pos", MPV_FORMAT_DOUBLE, &time) >= 0 && std::abs(time - expected) < .1;
                };
                if (!until("mpv has the sound from before the seek ready", [&] { return player.paused && readyAt(inside); })) return false;
                {
                    // mpv finishes this seek, but Player hears of it only after it has sent the next one.
                    if (i == 4) {
                        player.seek(3.2);
                        for (int tries = 0; tries < 300 && !readyAt(3.2); ++tries) QThread::msleep(10);
                    }
                    Hold before(player.handle()), after(player.handle());
                    before.request();
                    if (!before.wait()) {
                        qCritical("FAIL mpv waits for the seek and the start");
                        return false;
                    }
                    // Playback waits for the last of several seeks, also one sent after it was asked to start.
                    if (i == 1) player.seek(4);
                    if (i == 2) {
                        player.seek(4);
                        player.togglePause();
                    }
                    player.seek(6);
                    if (i != 2) player.togglePause();
                    if (i == 3) player.togglePause();
                    if (player.paused != (i == 3)) {
                        qCritical("FAIL the play button follows a start that waits for a seek");
                        return false;
                    }
                    after.request();
                    before.released.release();
                    if (!after.wait()) {
                        qCritical("FAIL mpv takes the seek and the start together");
                        return false;
                    }
                    // Player hears of the first seek while mpv has yet to start the last one.
                    QElapsedTimer held;
                    held.start();
                    while (held.elapsed() < 200) {
                        processSmokeEvents();
                        QThread::msleep(5);
                    }
                }
                if (i == 3) {
                    if (!wait(1500) || !player.paused || !enginePaused()) {
                        qCritical("FAIL a pause replaces a start that waits for a seek");
                        return false;
                    }
                    player.togglePause();
                }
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

            // Without mpv's word that a seek began, playback still starts, unless it's no longer wanted.
            headlessOutput();
            if (!play("Order.mkv", 1)) return false;
            mpv_request_event(player.handle(), MPV_EVENT_SEEK, 0);
            const auto waitingStart = [&](double target) {
                if (!player.paused) player.togglePause();
                if (!stopped("playback stops before a seek mpv says nothing about")) return false;
                player.seek(target);
                player.togglePause();
                return !player.paused;
            };
            if (!waitingStart(6) || !until("playback starts without mpv's word", [&] {
                return !player.paused && !enginePaused() && player.position > 6.3;
            })) return false;
            if (!waitingStart(3)) return false;
            player.togglePause();
            if (!wait(1500) || !player.paused || !enginePaused()) {
                qCritical("FAIL a pause also replaces a start without mpv's word");
                return false;
            }
            if (!waitingStart(6) || !play("Silent.mkv", 0)) return false;
            player.togglePause();
            if (!wait(1500) || !player.paused || !enginePaused()) {
                qCritical("FAIL a waiting start doesn't reach the next file");
                return false;
            }
            mpv_request_event(player.handle(), MPV_EVENT_SEEK, 1);
            // mpv refuses a seek once it has closed the file, which Player hears of later here.
            if (!play("Order.mkv", 1)) return false;
            player.togglePause();
            if (!stopped("playback stops before a refused seek")) return false;
            const char *stop[] = {"stop", nullptr};
            mpv_command_async(player.handle(), 0, stop);
            // mpv calls itself idle before it has closed the file, and sets its pause back to an earlier one when it has.
            QElapsedTimer closing;
            closing.start();
            while (!text(player.handle(), "path").isEmpty()) {
                if (closing.elapsed() > 10000) {
                    qCritical("FAIL mpv closes the file before a refused seek");
                    return false;
                }
                QThread::msleep(10);
            }
            const auto closed = closing.elapsed();
            player.seek(6);
            player.togglePause();
            QElapsedTimer refused;
            refused.start();
            for (bool goesOn = false; !goesOn;) {
                processSmokeEvents();
                const bool held = enginePaused();
                goesOn = !player.error.isEmpty() && !player.paused && !held;
                if (!goesOn && refused.elapsed() >= 800) {
                    qCritical() << "FAIL a refused seek doesn't hold playback back. Error:" << player.error << "Player paused:" << player.paused
                                << "mpv paused:" << held << "ms:" << refused.elapsed() << "ms to close the file:" << closed;
                    return false;
                }
                if (!goesOn) QThread::msleep(5);
            }
            // Opening a file clears the error. Playing it at a saved time is a seek and a start as well.
            if (!play("Order.mkv", 5)) return false;
            // A seek during playback leaves mpv running.
            int stops = 0;
            const auto watching = QObject::connect(&player, &Playback::changed, &player, [&] { stops += player.paused; });
            for (const double target : {8., 2., 7.}) {
                player.seek(target);
                if (!until("playback goes on through a seek", [&] { return player.position > target + .2 && player.position < target + 2; })) return false;
            }
            QObject::disconnect(watching);
            if (stops) {
                qCritical("FAIL a seek during playback doesn't pause it");
                return false;
            }
            qInfo("PASS playback starts after a seek unless it's no longer wanted");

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
