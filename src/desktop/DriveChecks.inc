            // Opens and plays files from a drive while smoke.sh watches what the window's thread asks it. The drive then
            // stops answering for a while. Only names are used here, since looking at the files would be such a question.
            const QString drive = qEnvironmentVariable("PLAYER_QT_DRIVE_TEST");
            const auto episode = [&](int number) { return QString("%1/Show S01E0%2.mkv").arg(drive).arg(number); };
            const auto playing = [&](const QString &path) { return player.loaded && !player.paused && player.path() == path && player.position > 0; };
            // mpv writes them with backslashes on Windows.
            const auto fileOf = [](const QVariant &track) { return QDir::fromNativeSeparators(track.toMap()["external"].toString()); };
            const auto subtitleNames = [&] {
                QStringList names;
                for (const auto &track : player.subtitleTracks) names << fileOf(track).section('/', -1);
                return names;
            };
            QStringList opened;
            QObject watcher;
            QObject::connect(&player, &Playback::mediaReady, &watcher, [&] { opened << player.path().section('/', -1); });
            const auto extra = drive + "/Extra.srt", kept = drive + "/Kept.srt";
            {
                // What was chosen before: subtitles from elsewhere on the drive, and some that Player made and lost its first copy of.
                bool saved = false;
                std::thread([&] {
                    PlaybackStore store;
                    auto record = store.load(episode(1));
                    record.externalSubtitles = {extra};
                    GeneratedSubtitle made;
                    made.id = "made";
                    made.source = GeneratedSubtitle::fingerprint(episode(1), {});
                    made.language = "en";
                    made.path = drive + "/Lost.srt";
                    made.cache = kept;
                    QFile file(kept);
                    if (file.open(QFile::ReadOnly)) made.sha = QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256);
                    record.rememberGenerated(made);
                    record.subtitleKey = PlaybackStore::trackKey(false, 0, -1, {}, {}, {}, extra);
                    saved = store.save(episode(1), record);
                }).join();
                if (!saved) { qCritical("FAIL no record for a file on the drive"); return false; }
            }
            const auto chosen = [&] {
                for (const auto &track : player.subtitleTracks)
                    if (track.toMap()["selected"].toBool()) return fileOf(track);
                return QString();
            };
            player.open(episode(1));
            if (!until("a file on a drive opens with its subtitles from elsewhere", [&] {
                return playing(episode(1)) && chosen() == extra && subtitleNames() == QStringList{"Show S01E01.srt", "Extra.srt", "Kept.srt"} &&
                    player.subtitleTracks.last().toMap()["generated"].toBool() && player.episodes.size() == 3;
            })) { qCritical() << subtitleNames() << chosen() << player.episodes; return false; }
            player.chooseTrack(true, 2);
            qmlContext(&root)->contextProperty("segments").value<QObject *>()->setProperty("limit", 50);
            player.togglePause();
            player.seek(6);
            player.togglePause();
            if (!until("another audio track plays from the drive", [&] { return playing(episode(1)) && player.audioTracks.last().toMap()["selected"].toBool() && player.position > 6; }))
                return false;
            player.stepEpisode(1);
            if (!until("the next episode opens from the drive", [&] { return playing(episode(2)); })) return false;
            player.showHistory();
            const auto song = drive + "/Languages/1.m4a";
            player.open(song);
            if (!until("a song with two tracks opens from the drive", [&] { return playing(song); })) return false;
            player.chooseTrack(true, 2);
            if (!until("its other track plays", [&] { return playing(song) && player.audioTracks.last().toMap()["selected"].toBool(); })) return false;
            auto *settings = qmlContext(&root)->contextProperty("prefs").value<QObject *>();
            settings->setProperty("crossfade", 2);
            player.setAudioPolicy("always");
            player.open(drive + "/Songs/1.flac");
            if (!until("a song blends into the next one on the drive", [&] { return player.path() == drive + "/Songs/2.flac" && player.audibleHandles().size() == 2 && player.position > .2; }))
                return false;
            settings->setProperty("crossfade", 0);
            // The system's Play key continues the last video.
            struct System final : DesktopMediaBackend {
                DesktopMediaState &state;
                int &shown;
                System(DesktopMediaState &state, int &shown) : state(state), shown(shown) {}
                void bringForward(QWindow &) override { ++shown; }
                void publish(const DesktopMediaState &published, bool) override { state = published; }
            };
            DesktopMediaState state;
            int shown = 0;
            DesktopMedia media(player, window, [&](DesktopMedia &, QWindow &) { return std::make_unique<System>(state, shown); });
            settings->setProperty("keyContinues", true);
            const auto press = [&](const char *name) {
                player.showHistory();
                if (!until(name, [&] { return state.resumable && state.path == episode(2) && !history.loading(drive); })) return false;
                media.command(MediaCommand::Play);
                return true;
            };
            if (!press("the Play key has the last video") || !until("the key opens it from the drive", [&] { return playing(episode(2)) && shown == 1; }))
                return false;

            // Every question waits from here on while the drive is silent.
            // Stuck ones go on waiting when the drive answers again.
            static std::atomic_bool silent = false, stuck = false;
            DriveQuestion::asking = [] {
                if (!silent) return;
                const bool waits = stuck;
                while (waits ? stuck : silent) QThread::msleep(2);
            };
            DriveQuestion::patience = 100;
            const auto answers = qScopeGuard([] { silent = stuck = false; });
            player.setVideoPolicy("history");
            player.open(episode(1));
            if (!until("a video plays before its drive stops answering", [&] { return playing(episode(1)) && chosen() == extra; })) return false;
            opened.clear();
            silent = true;
            QElapsedTimer clock;
            clock.start();
            player.open(episode(2));
            const auto once = clock.restart();
            for (int i = 0; i < 20; ++i) player.open(episode(2));
            const auto again = clock.elapsed();
            // Twenty times the wait would be two seconds.
            if (once > 1500 || again > 1500 || !player.opening() || player.path() != episode(1)) {
                qCritical() << "FAIL a silent drive holds up the window" << once << again << player.opening() << player.path();
                return false;
            }
            player.seek(9);
            if (!until("the open video plays on to its end while another one can't open", [&] { return player.paused && player.position > 11.9 && player.path() == episode(1); }) ||
                !player.opening()) return false;
            player.open(episode(3));
            silent = false;
            if (!until("the file chosen last opens once its drive answers", [&] { return playing(episode(3)); })) return false;
            for (int i = 0; i < 20; ++i) processSmokeEvents(), QThread::msleep(5);
            if (opened != QStringList{"Show S01E03.mkv"}) { qCritical() << "FAIL a late answer opens an old file" << opened; return false; }

            // Back in History, or without the file, nothing opens later.
            silent = true;
            player.open(episode(2));
            player.showHistory();
            if (player.opening()) { qCritical("FAIL going back to History leaves a file opening"); return false; }
            player.open(drive + "/Gone.mkv");
            if (!player.error.isEmpty()) { qCritical("FAIL a file counts as missing before its drive has answered"); return false; }
            silent = false;
            clock.start();
            while (player.opening() && clock.elapsed() < 12000) processSmokeEvents(), QThread::msleep(2);
            if (!player.error.contains("Gone.mkv") || !player.path().isEmpty() || opened.size() != 1) {
                qCritical() << "FAIL a missing file is reported once its drive answers" << player.error << player.path() << opened;
                return false;
            }
            player.dismissError();

            // The Play key waits for the drive too, without holding up the window, and still shows the video that it opens.
            player.open(episode(2));
            if (!until("the last video plays again", [&] { return playing(episode(2)); })) return false;
            shown = 0;
            player.showHistory();
            if (!until("the key can open it again", [&] { return state.resumable && !history.loading(drive); })) return false;
            silent = true;
            clock.start();
            media.command(MediaCommand::Play);
            if (clock.elapsed() > 1500 || !player.path().isEmpty()) { qCritical() << "FAIL the Play key waits for a silent drive" << clock.elapsed(); return false; }
            silent = false;
            if (!until("the key opens the last video once its drive answers", [&] { return playing(episode(2)) && shown == 1; })) return false;
            settings->setProperty("keyContinues", false);

            // The drive stops just as the video opens. It plays, and its other subtitles come later.
            const auto openAndStop = [&] {
                auto *once = new QObject(&watcher);
                QObject::connect(&player, &Playback::changed, once, [&, once] {
                    if (player.path() != episode(1) || player.loaded) return;
                    silent = true;
                    delete once;
                });
                player.showHistory();
                player.open(episode(1));
            };
            openAndStop();
            if (!until("a video plays while its drive doesn't answer about its subtitles", [&] { return playing(episode(1)); }) ||
                subtitleNames() != QStringList{"Show S01E01.srt"}) return false;
            silent = false;
            if (!until("its subtitles follow, with the one chosen before", [&] { return chosen() == extra && subtitleNames().size() == 3; })) return false;
            // The viewer's choice in the meantime counts more.
            openAndStop();
            if (!until("the video plays once more without them", [&] { return playing(episode(1)) && subtitleNames().size() == 1; })) return false;
            player.chooseTrack(false, 0);
            silent = false;
            if (!until("subtitles that come late don't undo what was chosen", [&] {
                return subtitleNames().size() == 3 && chosen().isEmpty();
            })) return false;
            // They come too late for the file that's open by then.
            stuck = true;
            openAndStop();
            if (!until("a video plays while its subtitles are stuck", [&] { return playing(episode(1)) && subtitleNames().size() == 1; })) return false;
            silent = false;
            player.open(episode(3));
            if (!until("another video opens meanwhile", [&] { return playing(episode(3)); })) return false;
            const auto own = subtitleNames();
            stuck = false;
            clock.start();
            while (clock.elapsed() < 500) processSmokeEvents(), QThread::msleep(5);
            if (subtitleNames() != own) { qCritical() << "FAIL subtitles that come late end up in another video" << subtitleNames(); return false; }
            // The drawer stays open for the episode chosen there, and closes for any other.
            root.setProperty("showEpisodes", true);
            const auto row = [&](int index) {
                QQuickItem *found = nullptr;
                if (auto *list = item("episodeList")) QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, found), index);
                return found;
            };
            if (!until("the drawer lists the episodes on the drive", [&] { return row(1) && item("leftPanel")->opacity() == 1; })) return false;
            silent = true;
            click(row(1), .5);
            if (!player.opening()) { qCritical("FAIL an episode chosen in the drawer waits for the drive"); return false; }
            silent = false;
            if (!until("the drawer stays open for the episode chosen there", [&] { return playing(episode(2)) && root.property("showEpisodes").toBool(); }))
                return false;
            player.open(episode(3));
            if (!until("the drawer closes for another file", [&] { return playing(episode(3)) && !root.property("showEpisodes").toBool(); })) return false;
            // A song never blends into the next one while its drive doesn't say that it's still there.
            settings->setProperty("crossfade", 2);
            const auto first = drive + "/Songs/1.flac";
            const auto fades = [&](const char *name) {
                char *value = mpv_get_property_string(player.handle(), "af");
                const auto found = QByteArray(value).contains(name);
                mpv_free(value);
                return found;
            };
            player.open(first);
            if (!until("the next song waits for its turn", [&] { return playing(first) && fades("fadeout"); })) return false;
            silent = true;
            if (!until("a song plays on at full level when the drive of the next one stops answering", [&] {
                return player.path() == first && player.position > 3 && player.audibleHandles().size() == 1 && !fades("fade");
            })) return false;
            silent = false;
            if (!until("the next song follows once its drive answers", [&] { return playing(drive + "/Songs/2.flac"); })) return false;
            settings->setProperty("crossfade", 0);
            player.open(episode(3));
            if (!until("a video plays again after the songs", [&] { return playing(episode(3)); })) return false;
            // What is dragged over the window only counts as playable once its drive says so.
            silent = true;
            player.lookAtDragged({QUrl::fromLocalFile(episode(1))});
            if (player.draggedOpens) { qCritical("FAIL a file on a silent drive promises to play"); return false; }
            silent = false;
            if (!until("a dragged file counts as playable once its drive answers", [&] { return player.draggedOpens; })) return false;
#include "OpeningChecks.inc"
#include "DriveStreamChecks.inc"
            DriveQuestion::asking = {};
