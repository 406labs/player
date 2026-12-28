        {
            // The system's Play/Pause key in History, through the handler that receives it. The stand-in
            // for the system keeps what Player publishes, since a headless run never registers for the keys.
            struct System final : DesktopMediaBackend {
                DesktopMediaState &state;
                explicit System(DesktopMediaState &state) : state(state) {}
                void publish(const DesktopMediaState &published, bool) override { state = published; }
            };
            DesktopMediaState state;
            DesktopMedia media(player, window, [&](DesktopMedia &, QWindow &) { return std::make_unique<System>(state); });
            const auto press = [&] { media.command(MediaCommand::Toggle); };
            const auto idle = [&] { return !state.playable() && !player.loaded && player.path().isEmpty(); };

            QTemporaryDir drives;
            const auto base = QFileInfo(drives.path()).canonicalFilePath(), drive = base + "/Series";
            const auto season = drive + "/Show", first = season + "/Show S01E01.mkv", second = season + "/Show S01E02.mkv";
            const auto song = QFileInfo(originalFile).dir().filePath("Season 2/Audio only.m4a");
            if (!QDir().mkpath(season) || !QFile::copy(originalFile, first) || !QFile::copy(originalFile, second)) return false;
            const auto mounted = [&](bool connected) {
                history.setVolumes([drive, connected] {
                    return connected ? QList<Volume>{{drive, "Series", "smoke:keys"}} : QList<Volume>{};
                });
            };
            mounted(true);
            PlaybackRecord record;
            record.position = 5;
            record.duration = 12;
            if (!PlaybackStore().save(first, record)) return false;
            history.opened(first, 12, 0, {}, false, {}, {});
            history.updateProgress(first, 5, 12);
            history.opened(song, 12, 0, {}, true, {}, {});
            history.refresh();
            const auto lastVideo = [&] { return item("historyHome")->property("lastVideo").toString(); };
            if (!until("History knows the last video, also after audio", [&] { return lastVideo() == first; })) return false;
            press();
            if (!scansDone("the Play/Pause key opens nothing in History by default") || !until("the system isn't offered the key", idle))
                return false;

            qualityPrefs->setProperty("keyContinues", true);
            if (!until("with the setting on, the system is offered the last video, paused", [&] {
                return state.resumable && state.title == "Show S01E01" && state.paused && state.video && !state.inhibitSleep();
            })) return false;
            press();
            press(); // Still opening, so there's nothing to pause yet.
            if (!until("the key continues the last video where it stopped, with its folder's files", [&] {
                return player.loaded && !player.paused && player.path() == first && player.position >= 5
                    && player.episodes.size() == 2 && player.episode == 0 && state.loaded && !state.resumable;
            })) return false;
            press();
            if (!until("with a video open, the key still pauses it", [&] { return player.paused && state.paused; })) return false;
            player.showHistory();
            if (!until("back in History, the key has the same video again", [&] {
                return state.resumable && state.title == "Show S01E01" && !player.loaded;
            })) return false;

            history.updateProgress(first, 12, 12);
            if (!until("after a finished video, the key has the next one, like its card", [&] {
                return state.resumable && state.title == "Show S01E02";
            })) return false;
            press();
            if (!until("the key plays the next video", [&] {
                return player.loaded && !player.paused && player.path() == second;
            })) return false;
            player.showHistory();
            if (!until("the next video is now the last one", [&] { return state.resumable && lastVideo() == second; })) return false;

            // Its file goes without History noticing. On Windows a thumbnail can hold it open for a moment.
            const auto saved = [] { return QSettings().value("history/recent").toByteArray(); };
            if (!until("the last video is deleted", [&] { return QFile::remove(second) || !QFile::exists(second); })) return false;
            auto before = saved();
            press();
            if (!until("the key opens nothing when the last video is gone, without an error or a change to History", [&] {
                return idle() && player.error.isEmpty() && saved() == before && lastVideo().isEmpty();
            })) return false;

            history.removeFile(second);
            if (!until("removing it from History brings back the one before", [&] { return state.resumable; })) return false;
            if (!until("the drive is unplugged", [&] { return QDir().rename(drive, base + "/unplugged"); })) return false;
            mounted(false);
            // History looks at the drives every few seconds. One that is back before that look isn't noticed.
            if (!until("History notices that the drive is away, so the system isn't offered the key", [&] {
                for (const auto &entry : history.groups())
                    if (entry.toMap()["path"] == first) return idle() && entry.toMap()["place"] == "disconnected";
                return false;
            })) return false;
            before = saved();
            press();
            if (!scansDone("the key does nothing while the drive is away") ||
                !until("the unplugged video stays in History without an error", [&] {
                    return idle() && player.error.isEmpty() && saved() == before;
                })) return false;
            if (!until("the drive returns", [&] { return QDir().rename(base + "/unplugged", drive); })) return false;
            mounted(true);
            if (!until("the key works again once the drive is back", [&] { return state.resumable && lastVideo().endsWith(".mkv"); }))
                return false;

            qualityPrefs->setProperty("keyContinues", false);
            if (!until("turning the setting off gives the key back", idle)) return false;
            history.removeFolder(season, false);
            history.removeFolder(QFileInfo(song).absolutePath(), true);
            history.setVolumes();
        }
