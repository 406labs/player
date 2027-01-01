        {
            // The system's Play/Pause key in History, through the handler that receives it. The stand-in
            // for the system keeps what Player publishes, since a headless run never registers for the keys.
            struct System final : DesktopMediaBackend {
                DesktopMediaState &state;
                int &withdrawn, &shown;
                System(DesktopMediaState &state, int &withdrawn, int &shown) : state(state), withdrawn(withdrawn), shown(shown) {}
                void bringForward(QWindow &) override { ++shown; }
                void publish(const DesktopMediaState &published, bool) override {
                    if (!published.playable()) ++withdrawn;
                    state = published;
                }
            };
            DesktopMediaState state;
            int withdrawn = 0, shown = 0;
            DesktopMedia media(player, window, [&](DesktopMedia &, QWindow &) { return std::make_unique<System>(state, withdrawn, shown); });
            const auto press = [&] { media.command(MediaCommand::Toggle); };
            const auto idle = [&] { return !state.playable() && !player.loaded && player.path().isEmpty(); };

            QTemporaryDir drives;
            const auto base = QFileInfo(drives.path()).canonicalFilePath(), drive = base + "/Series";
            const auto season = drive + "/Show", first = season + "/Show S01E01.mkv", second = season + "/Show S01E02.mkv";
            const auto song = base + "/Music/Song.m4a";
            if (!QDir().mkpath(season) || !QFile::copy(originalFile, first) || !QFile::copy(originalFile, second) ||
                !QDir().mkpath(base + "/Music") || !QFile::copy(QFileInfo(originalFile).dir().filePath("Season 2/Audio only.m4a"), song))
                return false;
            const Volume disk{drive, "Series", "smoke:keys"};
            // Until it's false again, no question about the drive gets an answer, so History goes on reading its folders.
            static std::atomic_bool slow = false;
            const auto answers = qScopeGuard([usual = DriveQuestion::patience, limit = DesktopMedia::patience] {
                slow = false;
                DriveQuestion::patience = usual;
                DesktopMedia::patience = limit;
            });
            const auto hold = [] { while (slow) QThread::msleep(2); };
            // One folder and a look at the drives can wait at a time, while the other folders are still read.
            QThreadPool::globalInstance()->setMaxThreadCount(qMax(4, QThreadPool::globalInstance()->maxThreadCount()));
            const auto mounted = [&](bool connected) {
                history.setVolumes([hold, disk, connected] {
                    hold();
                    return connected ? QList<Volume>{disk} : QList<Volume>{};
                });
            };
            mounted(true);
            PlaybackRecord record;
            record.position = 5;
            record.duration = 12;
            if (!PlaybackStore().save(first, record)) return false;
            history.opened(first, 12, 0, {}, false, {}, {}, disk);
            history.updateProgress(first, 5, 12);
            history.opened(song, 12, 0, {}, true, {}, {}, {});
            history.refresh();
            const auto lastVideo = [&] { return item("historyHome")->property("lastVideo").toString(); };
            if (!until("History knows the last video, also after audio", [&] { return lastVideo() == first; })) return false;
            press();
            if (!scansDone("the Play/Pause key opens nothing in History by default") || !until("the system isn't offered the key", idle))
                return false;

            if (state.continues || !state.lastVideo.isEmpty()) { qCritical("FAIL with the setting off, the key doesn't open Player"); return false; }
            media.continueLast();
            if (!scansDone("with the setting off, a Player that the key opened shows History") || !player.path().isEmpty()) return false;
            qualityPrefs->setProperty("keyContinues", true);
            // Player looks at the drives by itself too, and then reads the folder again.
            if (!until("with the setting on, the system is offered the last video, paused", [&] {
                return !history.loading(season) && state.resumable && state.title == "Show S01E01" && state.paused && state.video && !state.inhibitSleep()
                    && state.continues && state.lastVideo == "Show S01E01";
            })) return false;
            const auto stopped = [&](const QString &path, double position) {
                const auto last = media.last();
                return last.resumable && last.paused && last.video && last.path == path && qAbs(last.position - position) < .01 && qAbs(last.duration - 12) < .5;
            };
            if (!stopped(first, 5)) { qCritical("FAIL the system can show where the last video stopped"); return false; }
            press();
            press(); // Still opening, so there's nothing to pause yet.
            if (!until("the key continues the last video where it stopped, with its folder's files", [&] {
                return player.loaded && !player.paused && player.path() == first && player.position >= 5
                    && player.episodes.size() == 2 && player.episode == 0 && state.loaded && !state.resumable;
            })) return false;
            if (!until("the video that the key continues comes to the front", [&] { return shown == 1; })) return false;
            press();
            if (!until("with a video open, the key still pauses it", [&] { return player.paused && state.paused; })) return false;
            media.command(MediaCommand::Pause);
            if (!player.paused || !state.paused) { qCritical("FAIL a Pause key never plays a paused video"); return false; }
            if (shown != 1) { qCritical("FAIL a video that the key pauses stays where it is"); return false; }
            press();
            if (!until("the key plays it again", [&] { return !player.paused && !state.paused; })) return false;
            if (shown != 2) { qCritical("FAIL a paused video that the key plays comes to the front"); return false; }
            press();
            window.setFlag(Qt::WindowStaysOnTopHint);
            press();
            window.setFlag(Qt::WindowStaysOnTopHint, false);
            if (!until("the key pauses and plays in picture in picture", [&] { return !player.paused && !state.paused; })) return false;
            if (shown != 2) { qCritical("FAIL picture in picture doesn't take the keyboard"); return false; }
            press();
            window.setFlag(Qt::WindowStaysOnTopHint);
            window.setWindowStates(Qt::WindowMinimized);
            press();
            window.setWindowStates(Qt::WindowNoState);
            window.setFlag(Qt::WindowStaysOnTopHint, false);
            if (!until("the key pauses and plays in minimized picture in picture", [&] { return !player.paused && !state.paused; })) return false;
            if (shown != 3) { qCritical("FAIL minimized picture in picture comes back when the key plays the video"); return false; }
            const int offered = withdrawn;
            player.showHistory();
            if (!until("back in History, the key has the same video again", [&] {
                return state.resumable && state.title == "Show S01E01" && !player.loaded;
            }) || !scansDone("History has read its folders again")) return false;
            media.command(MediaCommand::Pause);
            if (!player.path().isEmpty()) { qCritical("FAIL a Pause key opens nothing in History"); return false; }
            if (withdrawn != offered || !state.resumable) {
                qCritical("FAIL Player stays the app that played last while a video closes");
                return false;
            }
            player.open(song);
            press();
            if (!until("the key leaves a file alone that is just opening", [&] { return player.loaded && player.path() == song; })) return false;
            shown = 0;
            press();
            press();
            if (!until("the key pauses and plays a song", [&] { return !player.paused && !state.paused; })) return false;
            if (shown) { qCritical("FAIL a song that the key plays stays in the background"); return false; }
            if (state.lastVideo != "Show S01E01") { qCritical("FAIL closing Player during a song leaves the last video to the key"); return false; }
            player.showHistory();
            if (!until("after a song, the key still has the last video", [&] { return state.resumable && state.path == first; })) return false;

            history.updateProgress(first, 12, 12);
            if (!until("after a finished video, the key has the next one, like its card", [&] {
                return state.resumable && state.title == "Show S01E02" && media.last().path == second && media.last().position == 0;
            })) return false;
            press();
            if (!until("the key plays the next video", [&] {
                return player.loaded && !player.paused && player.path() == second;
            })) return false;
            player.showHistory();
            if (!until("the next video is now the last one", [&] { return state.resumable && lastVideo() == second; })) return false;

            // The key waits while the folder is read, as the card does, because that can find a next episode.
            history.updateProgress(second, 12, 12);
            const auto third = season + "/Show S01E03.mkv";
            if (!QFile::copy(originalFile, third)) return false;
            history.expand(season, false, true);
            press();
            if (!player.path().isEmpty()) { qCritical("FAIL the key waits until the last video's folder has been read"); return false; }
            // Hold the event loop until the result is ready. A press queued behind it arrives when History
            // has the result, but before the card hears of it.
            if (!QThreadPool::globalInstance()->waitForDone(5000)) { qCritical("FAIL waiting for the last video's folder"); return false; }
            bool between = false;
            QMetaObject::invokeMethod(&media, [&] {
                for (const auto &entry : history.groups()) {
                    const auto group = entry.toMap();
                    if (group["path"] == second) between = !group["loading"].toBool() && group["next"] == third && lastVideo() == second;
                }
                press();
            }, Qt::QueuedConnection);
            if (!until("a new episode in the folder is next, so the early presses play it", [&] {
                return player.loaded && !player.paused && player.path() == third;
            })) return false;
            if (!between) { qCritical("FAIL the second press comes before the card has the new episode"); return false; }
            player.showHistory();
            history.removeFile(third);
            history.expand(season, false, false);
            if (!until("the new episode is next again", [&] { return state.resumable && state.path == third; }) ||
                !scansDone("History has found it in the folder")) return false;
            // On Windows a thumbnail can hold a file open for a moment.
            if (!until("the new episode is deleted", [&] { return QFile::remove(third) || !QFile::exists(third); })) return false;
            press();
            if (!until("a press finds that the next episode is gone, and the card's video is the target again", [&] {
                return state.resumable && state.path == second && !player.loaded && player.path().isEmpty();
            })) return false;

            // Its file goes, and the key is pressed before History notices.
            const auto saved = [] { return QSettings().value("history/recent").toByteArray(); };
            const auto trash = base + "/Trash.mkv";
            if (!until("the last video is moved to the trash", [&] { return QFile::rename(second, trash); })) return false;
            auto before = saved();
            press();
            if (!until("the key opens nothing when the last video is gone, without an error or a change to History", [&] {
                return idle() && player.error.isEmpty() && saved() == before && lastVideo().isEmpty();
            })) return false;
            if (!until("the last video is put back", [&] { return QFile::rename(trash, second); }) ||
                !until("the key has the last video again once its file is back", [&] { return state.resumable && state.path == second; }))
                return false;

            // Another folder's video with the same title, removed and brought back.
            const auto twin = drive + "/Twin/Show S01E02.mkv";
            if (!QDir().mkpath(drive + "/Twin") || !QFile::copy(originalFile, twin)) return false;
            history.opened(twin, 12, 0, {}, false, {}, {}, disk);
            history.refresh();
            if (!until("a video with the same title in another folder is a different track", [&] {
                return state.path == twin && state.title == "Show S01E02";
            })) return false;
            history.removeFolder(drive + "/Twin", false);
            if (!until("removing it offers the other one, not the same track", [&] { return state.path == second && state.title == "Show S01E02"; }))
                return false;
            history.undoRemoval();
            if (!until("undo offers it again", [&] { return state.path == twin; })) return false;
            history.removeFolder(drive + "/Twin", false);

            // The press has to find out about the file by itself, not from a folder that is still being read.
            if (!scansDone("History has read both folders")) return false;
            if (!until("the last video is deleted", [&] { return QFile::remove(second) || !QFile::exists(second); })) return false;
            history.removeFile(second);
            // The one before continued with the deleted file, so this press only reads the folder again.
            press();
            if (!until("removing it from History brings back the one before", [&] { return state.path == first && player.path().isEmpty(); }))
                return false;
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
            media.continueLast();
            if (!until("the drive returns", [&] { return QDir().rename(base + "/unplugged", drive); })) return false;
            mounted(true);
            if (!until("the key works again once the drive is back", [&] { return state.resumable && lastVideo().endsWith(".mkv"); }))
                return false;

            // The window waits for the video that the key asked for, so another one doesn't bring it forward.
            if (!scansDone("History has read the drive again")) return false;
            if (!player.path().isEmpty()) { qCritical("FAIL a key that opened Player without the drive has no effect later"); return false; }

            // The key opens Player, which can't tell yet whether the last video is there.
            shown = 0;
            history.refresh();
            media.continueLast();
            if (!player.path().isEmpty()) { qCritical("FAIL a key that opened Player waits for the last video's folder"); return false; }
            if (!until("a key that opened Player continues the last video", [&] {
                return player.loaded && !player.paused && player.path() == first && shown == 1;
            })) return false;
            player.showHistory();
            // The key was for one entry. Without it, the video before it isn't what was asked for.
            history.opened(twin, 12, 0, {}, false, {}, {}, disk);
            history.refresh();
            media.continueLast();
            history.removeFolder(drive + "/Twin", false);
            if (!until("a key that opened Player is forgotten once its video is removed from History", [&] {
                return state.resumable && state.path == first;
            }) || !scansDone("History has read the folder of the video before it") || !player.path().isEmpty()) return false;
            // A drive that comes back at another mount point has the same entries under new paths.
            const auto moved = drive + "/Moved/Show S01E02.mkv";
            if (!QDir().mkpath(drive + "/Moved") || !QFile::copy(originalFile, moved)) return false;
            history.opened(twin, 12, 0, {}, false, {}, {}, disk);
            history.refresh();
            media.continueLast();
            bool relocated = false;
            history.relocate(drive + "/Twin", drive + "/Moved", [&relocated](bool found) { relocated = found; });
            if (!relocated) return false;
            if (!until("a key that opened Player continues a video that has moved with its folder", [&] {
                return player.loaded && !player.paused && player.path() == moved;
            })) return false;
            player.showHistory();
            history.removeFolder(drive + "/Moved", false);
            if (!until("the first video is the last one again", [&] { return state.resumable && state.path == first; })) return false;
            history.refresh();
            media.continueLast();
            player.open(song);
            if (!until("a file that opens first stays open", [&] { return player.loaded && player.path() == song; }) ||
                !scansDone("History has read the folders behind it") || player.path() != song) return false;
            player.showHistory();
            if (!until("the last video is back after it", [&] { return state.resumable && state.path == first; }) ||
                !scansDone("History has read its folders once more")) return false;

            const auto offer = [&](const char *name, const QString &path) {
                history.opened(path, 12, 0, {}, false, {}, {}, disk);
                history.refresh();
                return until(name, [&] { return state.resumable && state.path == path; }) && scansDone("History has read its folder");
            };
            // The key while History reads the folder, for as long as each check needs.
            const auto reading = [&](const char *name) {
                shown = 0;
                slow = true;
                history.refresh();
                press();
                press();
                media.command(MediaCommand::Pause);
                return until(name, [&] {
                    return history.loading(season) && !history.loading(QFileInfo(song).absolutePath()) && player.path().isEmpty() && !player.opening();
                });
            };
            const auto forgotten = [&](const char *name) {
                slow = false;
                if (!scansDone("the drive has answered")) return false;
                return until(name, [&] { return player.path().isEmpty() && !player.opening(); });
            };
            const int kept = withdrawn;
            if (!reading("the key waits while the last video's folder is read, but not for other folders")) return false;
            if (withdrawn != kept || !state.resumable || state.path != first || !state.paused) {
                qCritical("FAIL the system still has the last video while the key waits");
                return false;
            }
            slow = false;
            if (!until("the key continues the last video once its folder has been read", [&] {
                return player.loaded && !player.paused && player.path() == first && shown == 1;
            })) return false;
            player.showHistory();
            if (!scansDone("History has read the folder after it") || !reading("the key waits again")) return false;
            player.open(base + "/Gone.mkv");
            if (player.error.isEmpty()) { qCritical("FAIL a file that is gone can't be opened"); return false; }
            player.dismissError();
            if (!forgotten("the key is forgotten once another file was chosen, even one that is gone")) return false;
            DesktopMedia::patience = 0;
            if (!reading("the key waits for a drive that doesn't answer") ||
                !forgotten("the key is forgotten when the drive takes too long")) return false;
            DesktopMedia::patience = 30000;
            if (!until("the drive is unplugged once more", [&] { return QDir().rename(drive, base + "/unplugged"); })) return false;
            mounted(false);
            if (!reading("the key waits for a drive that is away") || !forgotten("the key is forgotten when the drive is away") ||
                !until("the system isn't offered the key without the drive", idle)) return false;
            if (!until("the drive returns once more", [&] { return QDir().rename(base + "/unplugged", drive); })) return false;
            mounted(true);
            history.refresh();
            if (!until("the last video is there again", [&] { return state.resumable && state.path == first; }) ||
                !forgotten("the key doesn't count once the drive is back")) return false;
            // The folder has been read, but the drive doesn't say whether the file is still there.
            DriveQuestion::asking = hold;
            DriveQuestion::patience = 0;
            slow = true;
            press();
            history.removeFolder(season, false);
            if (!until("the last video is removed while the key waits for its file", [&] { return state.path != first; }) ||
                !forgotten("the key is forgotten with it")) return false;
            DriveQuestion::patience = 10000;
            if (!offer("the key has its video back", first)) return false;

            shown = 0;
            press();
            const bool asked = !player.path().isEmpty() && !player.loaded;
            player.open(twin);
            if (!until("another video opens before the one that the key asked for has loaded", [&] {
                return asked && player.loaded && !player.paused && player.path() == twin;
            }) || !scansDone("the other video keeps playing")) return false;
            if (shown) { qCritical("FAIL a video that the key didn't ask for stays in the background"); return false; }
            player.showHistory();
            const auto sound = drive + "/Sound/Sound.mkv", broken = drive + "/Broken/Broken.mkv";
            if (!QDir().mkpath(drive + "/Sound") || !QFile::copy(song, sound) || !QDir().mkpath(drive + "/Broken")) return false;
            if (QFile file(broken); !file.open(QIODevice::WriteOnly) || file.write("x") != 1) return false;
            if (!offer("the last video has lost its picture", sound)) return false;
            press();
            if (!until("the key plays its sound", [&] { return player.loaded && !player.paused && player.path() == sound; }) ||
                !scansDone("the sound keeps playing")) return false;
            if (shown) { qCritical("FAIL a file without a picture stays in the background"); return false; }
            player.showHistory();
            if (!offer("the last video is damaged", broken)) return false;
            press();
            QElapsedTimer opening;
            opening.start();
            while (player.error.isEmpty() && opening.elapsed() < 12000) {
                processSmokeEvents();
                QThread::msleep(5);
            }
            if (player.error.isEmpty() || player.loaded || shown) {
                qCritical("FAIL a video that can't be played stays in the background");
                return false;
            }
            player.dismissError();
            for (const auto &path : {twin, sound, broken})
                for (bool audio : {false, true}) history.removeFolder(QFileInfo(path).absolutePath(), audio);
            if (!until("the key has the first video again", [&] { return state.resumable && state.path == first; })) return false;

            qualityPrefs->setProperty("keyContinues", false);
            if (!until("turning the setting off gives the key back", [&] { return idle() && !state.continues && state.lastVideo.isEmpty(); }))
                return false;
            player.open(first);
            if (!until("a video is open with the setting off", [&] { return player.loaded && player.path() == first && state.loaded; })) return false;
            shown = 0;
            press();
            press();
            if (!until("the key pauses and plays it", [&] { return !player.paused && !state.paused; })) return false;
            if (shown) { qCritical("FAIL with the setting off, the key leaves the window where it is"); return false; }
            player.showHistory();
            history.removeFolder(season, false);
            history.removeFolder(QFileInfo(song).absolutePath(), true);
            history.setVolumes();
        }
