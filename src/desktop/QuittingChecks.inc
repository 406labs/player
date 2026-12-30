            // Quits while a drive doesn't answer. smoke.sh checks that Player ends and has kept the place.
            static std::atomic_bool asked = false;
            // As good as never: smoke.sh gives up long before.
            static const auto silence = [] {
                asked = true;
                QThread::sleep(600);
            };
            player.seek(7);
            if (!player.paused) player.togglePause();
            if (!until("a place to keep", [&] { return player.paused && std::abs(player.position - 7) < .1; })) return false;
            if (qgetenv("PLAYER_QT_QUIT_TEST") == "video") {
                // mpv waits for a track on the drive.
                mpv_stream_cb_add_ro(player.handle(), "silent", nullptr, [](void *, char *, mpv_stream_cb_info *info) -> int {
                    info->read_fn = [](void *, char *, uint64_t) -> int64_t {
                        silence();
                        return -1;
                    };
                    info->close_fn = [](void *) {};
                    return 0;
                });
                const char *add[] = {"audio-add", "silent://", "auto", nullptr};
                if (mpv_command_async(player.handle(), 0, add) < 0) return false;
            } else {
                // Looking for drives waits for it.
                history.setVolumes([]() -> QList<Volume> {
                    silence();
                    return {};
                });
                history.refresh();
                history.setWatching(true);
            }
            if (!until("the drive is asked", [] { return asked.load(); })) return false;
            // Even what changes at the last moment is on disk before Player cleans up, as that can end at any time.
            QTimer::singleShot(0, qApp, [&] {
                player.setVolume(37);
                qmlContext(&root)->contextProperty("onlineSubs").value<QObject *>()->setProperty("saveBesideMedia", true);
                QCoreApplication::quit();
            });
            QCoreApplication::exec();
            // A new QSettings would save what still waits, so read the file itself.
            QFile saved(QSettings().fileName());
            const auto contents = saved.open(QIODevice::ReadOnly) ? saved.readAll() : QByteArray();
            // The place is in the video's own record and in History.
            if (!contents.contains("volume=37") || !contents.contains("saveBesideMedia=true") || contents.count("position\\\":7") != 2) {
                qCritical("FAIL everything is saved before Player cleans up");
                return false;
            }
            qInfo("PASS everything is saved before Player cleans up");
