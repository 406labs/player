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
            QTimer::singleShot(0, qApp, &QCoreApplication::quit);
            QCoreApplication::exec();
