        {
            // Audio tracks mpv can't decode, next to ones it can.
            const QDir folder(QFileInfo(originalFile).dir().filePath("Undecodable"));
            auto *banner = item("errorBanner");
            auto *close = item("dismissError");
            if (!banner || !close) return false;
            const auto playing = [&] {
                char *value = mpv_get_property_string(player.handle(), "aid");
                const int id = QByteArray(value).toInt();
                mpv_free(value);
                return id;
            };
            const auto play = [&](const char *name) {
                player.openAt(folder.filePath(name), 0);
                return until(name, [&] { return player.loaded && player.title == name && player.position > .2; });
            };
            // The track that plays goes on, and nothing about the failed choice is kept.
            const auto refused = [&](const char *name, const QString &track, int id, const std::function<void()> &choose) {
                const auto remembered = QSettings().value("trackChoices/audio");
                const auto saved = player.playbackRecord().audioKey;
                const double before = player.position;
                choose();
                return until(name, [&] {
                    return card("audio", "Player can’t decode " + track) && playing() == id && player.position > before && !player.paused;
                }) && QSettings().value("trackChoices/audio") == remembered && player.playbackRecord().audioKey == saved;
            };
            const auto cycle = [&] { player.cycleTrack(true); };
            const auto choose = [&](int id) { return [&player, id] { player.chooseTrack(true, id); }; };

            if (!play("Middle.mp4") || playing() != 1) return false;
            cycle();
            if (!until("A passes over a track mpv can't decode", [&] { return card("audio", "Audio 3/3 · Track 3 · fra") && playing() == 3; })) return false;
            cycle();
            if (!until("A returns to the first track", [&] { return card("audio", "Audio 1/3 · Track 1 · eng") && playing() == 1; })) return false;
            if (!refused("choosing a track mpv can't decode keeps the sound", "Track 2 · spa (AC-4)", 1, choose(2))) return false;
            // English is remembered now, and here that track is one mpv can't decode.
            if (!play("First.mp4") || playing() != 3 || banner->isVisible()) {
                qCritical() << "FAIL a remembered language keeps the sound" << playing();
                return false;
            }
            if (!refused("A says why it can't change the track", "Track 1 · eng (AC-4)", 3, cycle) ||
                !refused("A doesn't get stuck", "Track 1 · eng (AC-4)", 3, cycle)) return false;
            // Without a picture, mpv closes a file whose audio it can't decode.
            if (!play("Damaged song.mkv") || playing() != 2 || !player.audioOnly()) {
                qCritical() << "FAIL a song whose remembered track is damaged plays another" << playing();
                return false;
            }
            if (!play("Damaged.mkv") || playing() == 1 || banner->isVisible()) {
                qCritical() << "FAIL a track whose decoder fails isn't restored" << playing();
                return false;
            }
            int64_t picture = 0;
            if (mpv_get_property(player.handle(), "current-tracks/video/id", MPV_FORMAT_INT64, &picture) < 0) {
                qCritical("FAIL a video with a damaged audio track lost its picture");
                return false;
            }
            if (!refused("a track whose decoder fails gives way to the last one", "Track 1 · eng (Vorbis)", playing(), choose(1))) return false;
            player.chooseTrack(true, 3);
            cycle();
            if (!until("A passes over a track whose decoder failed", [&] { return card("audio", "Audio 2/3 · Track 2 · spa") && playing() == 2; })) return false;
            // Spanish is remembered now, so nothing has tried the damaged track yet. mpv gets a jump that it hasn't begun
            // again with each change, also with the one back.
            const auto landed = [&](double place) {
                double time = -1;
                int seeking = 1;
                mpv_get_property(player.handle(), "time-pos", MPV_FORMAT_DOUBLE, &time);
                mpv_get_property(player.handle(), "seeking", MPV_FORMAT_FLAG, &seeking);
                return !seeking && time >= place - .01 && time < place + 1;
            };
            if (!play("Damaged.mkv") || playing() != 2 ||
                !refused("a track whose decoder fails right after a jump gives way too", "Track 1 · eng (Vorbis)", 2, [&] { player.seek(2); player.chooseTrack(true, 1); }) ||
                !until("the jump before it lands", [&] { return landed(2); })) return false;
            if (!play("Damaged song.mkv") || playing() != 2 ||
                !refused("a song goes on after choosing a damaged track", "Track 1 · eng (Vorbis)", 2, choose(1))) return false;
            if (!play("Song.m4a") || !player.audioOnly() ||
                !refused("a song goes on after a track mpv can't decode", "Track 2 · spa (AC-4)", playing(), choose(2))) return false;

            const auto silent = [&] {
                return banner->isVisible() && player.error.isEmpty() && !player.paused &&
                    banner->property("notice").toString() == "There’s no sound because Player can’t decode this video’s audio (AC-4).";
            };
            if (!play("None.mp4") || !until("a video whose audio can't be decoded says so", silent)) return false;
            if (!output.isEmpty()) capture().save(output + ".undecodable.png");
            if (!refused("A names a track when none can be decoded", "Track 1 · eng (AC-4)", 0, cycle)) return false;
            // The sound output goes away too, which makes no difference here.
            for (auto *mpv : player.handles()) {
                mpv_set_property_string(mpv, "ao-pcm-file", folder.filePath("missing/sound.wav").toUtf8().constData());
                mpv_set_property_string(mpv, "ao", "pcm");
            }
            player.seek(1);
            QElapsedTimer waited;
            waited.start();
            if (!until("a lost sound output doesn't change the reason", [&] { return waited.elapsed() > 1500; }) || !silent()) return false;
            for (auto *mpv : player.handles()) mpv_set_property_string(mpv, "ao", "null");
            click(close, .5);
            if (!until("the reason can be dismissed", [&] { return !banner->isVisible(); })) return false;
            if (!play("None.mp4") || !until("reopening the video gives the reason again", silent)) return false;
            if (!play("Middle.mp4") || banner->isVisible()) return false;
        }
