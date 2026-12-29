        {
            // On a network drive mpv keeps what it has read, and a seek can return to it. What it read before a track
            // change lacks the new track's lines.
            const auto path = QFileInfo(QFileInfo(originalFile).dir().filePath("Tracks/Lines.mkv")).canonicalFilePath();
            const auto number = [&](const char *name) {
                double value = -1;
                mpv_get_property(player.handle(), name, MPV_FORMAT_DOUBLE, &value);
                return value;
            };
            const auto shows = [&](double time, const char *line) {
                char *text = mpv_get_property_string(player.handle(), "sub-text");
                const bool right = qstrcmp(text, line) == 0;
                mpv_free(text);
                int seeking = 1;
                return right && mpv_get_property(player.handle(), "seeking", MPV_FORMAT_FLAG, &seeking) >= 0 && !seeking &&
                    std::abs(number("time-pos") - time) < .3;
            };
            const auto choose = [&](int index) { player.chooseTrack(false, player.subtitleTracks.at(index).toMap()["trackId"].toInt()); };
            mpv_set_property_string(player.handle(), "demuxer-seekable-cache", "yes");
            mpv_set_property_string(player.handle(), "demuxer-readahead-secs", "5");
            player.setVideoPolicy("never");
            player.openAt(path, 10);
            if (!until("a video with a line each second opens", [&] { return player.loaded && player.subtitleTracks.size() == 2; })) return false;
            player.togglePause();
            const std::pair<const char *, std::function<void()>> ways[] = {
                {"chosen in the menu", [&] { choose(1); }},
                {"chosen with the key", [&] { player.cycleTrack(false); }},
                {"chosen after turning subtitles off", [&] { player.chooseTrack(false, 0); choose(1); }},
            };
            for (const auto &[way, change] : ways) {
                choose(0);
                player.seek(10.5);
                if (!until("mpv has read a part of the video", [&] { return player.paused && shows(10.5, "A10") && number("demuxer-cache-time") > 14; })) return false;
                player.seek(40.5);
                if (!until("the video shows another part", [&] { return shows(40.5, "A40"); })) return false;
                change();
                player.seek(10.5);
                const auto name = QString("subtitles %1 also show where mpv has read before").arg(way);
                if (!until(qPrintable(name), [&] { return shows(10.5, "B10"); })) return false;
            }
            mpv_set_property_string(player.handle(), "demuxer-readahead-secs", "1");
            mpv_set_property_string(player.handle(), "demuxer-seekable-cache", "auto");
        }
        {
            // After a track change mpv reads the file again, up to where it was. A seek that arrives meanwhile must still
            // land where it was sent, with its picture. This video has no sound and a single keyframe, so without that
            // keyframe it runs to its end. mpv gets nothing it has read before until a seek has begun, so the seek always
            // arrives in time, on any computer.
            struct Reads {
                QFile file;
                qint64 furthest = 0;
            };
            static std::atomic<bool> seekBegan, readWaits, readWaited;
            seekBegan = true;
            const auto path = QFileInfo(QFileInfo(originalFile).dir().filePath("Tracks/One keyframe.mkv")).canonicalFilePath();
            mpv_stream_cb_add_ro(player.handle(), "waiting", nullptr, [](void *, char *address, mpv_stream_cb_info *info) -> int {
                auto reads = std::make_unique<Reads>();
                reads->file.setFileName(QString::fromUtf8(address + qstrlen("waiting://")));
                if (!reads->file.open(QIODevice::ReadOnly)) return MPV_ERROR_LOADING_FAILED;
                info->cookie = reads.release();
                info->read_fn = [](void *cookie, char *data, uint64_t size) -> int64_t {
                    auto &[file, furthest] = *static_cast<Reads *>(cookie);
                    const qint64 start = file.pos();
                    if (start < furthest && !seekBegan) {
                        readWaits = true;
                        for (const QDeadlineTimer limit(5000); !seekBegan && !limit.hasExpired();) QThread::msleep(1);
                        readWaits = false;
                        if (seekBegan) readWaited = true;
                    }
                    const qint64 count = file.read(data, qint64(size));
                    // A look at the index, at the end of the file, doesn't count.
                    if (start <= furthest) furthest = qMax(furthest, start + count);
                    return count;
                };
                info->seek_fn = [](void *cookie, int64_t offset) -> int64_t {
                    return static_cast<Reads *>(cookie)->file.seek(offset) ? offset : int64_t(MPV_ERROR_GENERIC);
                };
                info->size_fn = [](void *cookie) -> int64_t { return static_cast<Reads *>(cookie)->file.size(); };
                info->close_fn = [](void *cookie) { delete static_cast<Reads *>(cookie); };
                return 0;
            });
            // mpv asks here before it opens a file, so Player itself opens this one as it opens any other.
            const std::unique_ptr<mpv_handle, void (*)(mpv_handle *)> watcher(mpv_create_weak_client(player.handle(), "waiting"), mpv_destroy);
            mpv_hook_add(watcher.get(), 0, "on_load", 0);
            const auto watch = [&] {
                for (;;) {
                    const auto *event = mpv_wait_event(watcher.get(), 0);
                    if (event->event_id == MPV_EVENT_NONE || event->event_id == MPV_EVENT_SHUTDOWN) return;
                    if (event->event_id == MPV_EVENT_SEEK) seekBegan = true;
                    if (event->event_id != MPV_EVENT_HOOK) continue;
                    mpv_set_property_string(watcher.get(), "stream-open-filename", ("waiting://" + path.toUtf8()).constData());
                    mpv_hook_continue(watcher.get(), static_cast<mpv_event_hook *>(event->data)->id);
                }
            };
            const auto beforeTrackChange = [&] {
                watch();
                seekBegan = readWaited = false;
            };
            const auto arrivedInTime = [&] {
                if (readWaited) return true;
                qCritical("FAIL mpv was reading the file again when the seek began");
                return false;
            };
            const auto track = [&](int index) { return player.subtitleTracks.at(index).toMap(); };
            const auto choose = [&](int index) { player.chooseTrack(false, track(index)["trackId"].toInt()); };
            // Player shows the place it asked for until the seek lands, so ask mpv, which does the same while it seeks.
            // The picture is blue for the first 30 seconds, then red, and green from 48 seconds on.
            const auto shows = [&](double from, double to) {
                watch();
                double time = -1;
                int seeking = 1, ended = 1;
                if (!player.loaded || player.mediaPath() != path || player.subtitleTracks.size() != 2 ||
                    mpv_get_property(player.handle(), "seeking", MPV_FORMAT_FLAG, &seeking) < 0 || seeking ||
                    mpv_get_property(player.handle(), "eof-reached", MPV_FORMAT_FLAG, &ended) < 0 || ended ||
                    mpv_get_property(player.handle(), "time-pos", MPV_FORMAT_DOUBLE, &time) < 0 ||
                    time < from - .01 || time > to) return false;
                const auto *video = item("video");
                const auto color = capture().pixelColor(int(video->width() / 2), int(video->height() / 4));
                return from < 48 ? color.red() > 200 && color.green() < 60 : color.green() > 200 && color.red() < 60;
            };
            player.setVideoPolicy("never");
            player.openAt(path, 50);
            if (!until("a video with one keyframe opens where it was asked to", [&] { return shows(50, 53); })) return false;
            for (int i = 0; i < 4; ++i) {
                const double place = i % 2 ? 50 : 41;
                beforeTrackChange();
                choose(track(1)["selected"].toBool() ? 0 : 1);
                if (!until("mpv reads the file again after a track change", [&] { return readWaits.load(); })) return false;
                player.seek(place);
                if (!until("a skip right after a track change lands where it was sent", [&] { return shows(place, place + 3); }) || !arrivedInTime()) return false;
            }
            player.togglePause();
            player.seek(45);
            if (!until("the video is paused before a step back", [&] { return player.paused && shows(45, 45.1); })) return false;
            beforeTrackChange();
            choose(track(1)["selected"].toBool() ? 0 : 1);
            if (!until("mpv reads the file again after a track change", [&] { return readWaits.load(); })) return false;
            player.findChild<Navigation *>()->frame(-1);
            if (!until("a step back right after a track change shows the picture before", [&] { return shows(44.4, 44.6); }) || !arrivedInTime()) return false;
            // mpv takes the first track by itself. Player has to select the second one again each time the video opens,
            // just before it continues at the saved place.
            choose(1);
            player.togglePause();
            player.seek(40);
            if (!until("the video is left at its saved place", [&] { return !player.paused && shows(40, 43); })) return false;
            for (int i = 0; i < 5; ++i) {
                player.showHistory();
                // An opening that ran to the end would have saved the end, so the video would count as watched and start over.
                const auto saved = PlaybackStore().load(path);
                const double place = saved.resumePosition();
                if (saved.watched() || place < 40 || place > 47) {
                    qCritical("FAIL the saved place is kept, now %f and %d%% watched", saved.position, saved.percent());
                    return false;
                }
                if (i == 4) break;
                beforeTrackChange();
                player.open(path);
                if (!until("a video with another subtitle track continues at its saved place", [&] {
                        return shows(place, place + 3) && track(1)["selected"].toBool();
                    }) || !arrivedInTime()) return false;
            }
            qInfo("PASS the saved place is kept");
            player.setVideoPolicy("ask");
        }
