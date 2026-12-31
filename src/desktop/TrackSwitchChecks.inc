        {
            // On a network drive mpv keeps what it has read, and a seek can return to it. What it read before a track
            // change lacks the new track's lines.
            const auto path = QFileInfo(QFileInfo(originalFile).dir().filePath("Tracks/Lines.mkv")).canonicalFilePath();
            const auto number = [&](const char *name) {
                double value = -1;
                mpv_get_property(player.handle(), name, MPV_FORMAT_DOUBLE, &value);
                return value;
            };
            // What a wait still lacks, so that a failure explains itself.
            QString missing;
            const auto wait = [&](const QString &name, auto passed) {
                if (until(qPrintable(name), passed)) return true;
                qCritical().noquote() << "FAIL" << name << "because" << missing;
                return false;
            };
            const auto selected = [&](int index) {
                missing = QString("Player doesn't show subtitle track %1 as selected").arg(index + 1);
                return player.subtitleTracks.at(index).toMap()["selected"].toBool();
            };
            const auto shows = [&](double time, const QString &track) {
                char *text = mpv_get_property_string(player.handle(), "sub-text");
                const QString line(text), expected = track + QString::number(int(time));
                mpv_free(text);
                int seeking = 1;
                mpv_get_property(player.handle(), "seeking", MPV_FORMAT_FLAG, &seeking);
                const double place = number("time-pos");
                missing = QString("mpv shows \"%1\" at %2%3, not \"%4\" at %5").arg(line).arg(place).arg(seeking ? ", still seeking" : "", expected).arg(time);
                return line == expected && !seeking && std::abs(place - time) < .3;
            };
            const auto readUpTo = [&](double time) {
                missing = QString("mpv has read up to %1, not %2").arg(number("demuxer-cache-time")).arg(time);
                return number("demuxer-cache-time") > time;
            };
            // Whether mpv can return to this place without reading the file again.
            const auto keeps = [&](double time) {
                char *state = mpv_get_property_string(player.handle(), "demuxer-cache-state");
                const auto ranges = QJsonDocument::fromJson(state).object()["seekable-ranges"].toArray();
                mpv_free(state);
                missing = "it kept " + QJsonDocument(ranges).toJson(QJsonDocument::Compact);
                return std::any_of(ranges.begin(), ranges.end(), [&](const auto &range) {
                    return range.toObject()["start"].toDouble() <= time && range.toObject()["end"].toDouble() > time;
                });
            };
            const auto choose = [&](int index) { player.chooseTrack(false, player.subtitleTracks.at(index).toMap()["trackId"].toInt()); };
            mpv_set_property_string(player.handle(), "demuxer-seekable-cache", "yes");
            mpv_set_property_string(player.handle(), "demuxer-readahead-secs", "5");
            player.setVideoPolicy("never");
            player.openAt(path, 5);
            if (!until("a video with a line each second opens", [&] { return player.loaded && player.subtitleTracks.size() == 2; })) return false;
            player.togglePause();
            if (!stopped("the video stops before its subtitles change")) return false;
            const std::pair<const char *, std::function<void()>> ways[] = {
                {"chosen in the menu", [&] { choose(1); }},
                {"chosen with the key", [&] { player.cycleTrack(false); }},
                {"chosen after turning subtitles off", [&] { player.chooseTrack(false, 0); choose(1); }},
            };
            // Each way has its own place, so none of its jumps repeats an earlier one.
            double place = 10.5;
            for (const auto &[way, change] : ways) {
                // Player has to know the first track before the jump. Otherwise the jump away also starts afresh, and mpv
                // keeps nothing to return to.
                choose(0);
                if (!wait("the first subtitles are selected", [&] { return selected(0); })) return false;
                player.seek(place);
                // Player hasn't heard yet that mpv has begun this jump, and still must not drop what it reads there.
                const auto read = [&] { return shows(place, "A") && readUpTo(place + 3); };
                for (const QDeadlineTimer limit(5000); !read() && !limit.hasExpired();) QThread::msleep(5);
                if (!read()) {
                    qCritical().noquote() << "FAIL mpv has read a part of the video because" << missing;
                    return false;
                }
                player.seek(40.5);
                if (!wait("the video shows another part and mpv keeps the first one", [&] { return shows(40.5, "A") && keeps(place); })) return false;
                change();
                player.seek(place);
                if (!wait(QString("subtitles %1 also show where mpv has read before").arg(way), [&] { return shows(place, "B") && selected(1); })) return false;
                place += 4;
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
            static std::atomic<int> seeksToCome;
            static std::atomic<bool> readWaits, readTooEarly;
            seeksToCome = 0;
            const auto path = QFileInfo(QFileInfo(originalFile).dir().filePath("Tracks/One keyframe.mkv")).canonicalFilePath();
            mpv_stream_cb_add_ro(player.handle(), "waiting", nullptr, [](void *, char *address, mpv_stream_cb_info *info) -> int {
                auto reads = std::make_unique<Reads>();
                reads->file.setFileName(QString::fromUtf8(address + qstrlen("waiting://")));
                if (!reads->file.open(QIODevice::ReadOnly)) return MPV_ERROR_LOADING_FAILED;
                info->cookie = reads.release();
                info->read_fn = [](void *cookie, char *data, uint64_t size) -> int64_t {
                    auto &[file, furthest] = *static_cast<Reads *>(cookie);
                    const qint64 start = file.pos();
                    if (start < furthest && seeksToCome > 0) {
                        readWaits = true;
                        for (const QDeadlineTimer limit(5000); seeksToCome > 0 && !limit.hasExpired();) QThread::msleep(1);
                        readWaits = false;
                        if (seeksToCome > 0) readTooEarly = true;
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
                    if (event->event_id == MPV_EVENT_SEEK && seeksToCome > 0) --seeksToCome;
                    if (event->event_id != MPV_EVENT_HOOK) continue;
                    mpv_set_property_string(watcher.get(), "stream-open-filename", ("waiting://" + path.toUtf8()).constData());
                    mpv_hook_continue(watcher.get(), static_cast<mpv_event_hook *>(event->data)->id);
                }
            };
            const auto beforeTrackChange = [&](int seeks) {
                watch();
                readTooEarly = false;
                seeksToCome = seeks;
            };
            const auto arrivedInTime = [&] {
                if (!readTooEarly && seeksToCome == 0) return true;
                qCritical("FAIL the seek began before mpv had read the file again");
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
                beforeTrackChange(1);
                choose(track(1)["selected"].toBool() ? 0 : 1);
                if (!until("mpv reads the file again after a track change", [&] { return readWaits.load(); })) return false;
                player.seek(place);
                if (!until("a skip right after a track change lands where it was sent", [&] { return shows(place, place + 3); }) || !arrivedInTime()) return false;
            }
            player.togglePause();
            player.seek(45);
            if (!until("the video is paused before a step back", [&] { return player.paused && shows(45, 45.1); })) return false;
            beforeTrackChange(1);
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
                // mpv goes to the saved place by itself as it opens the file. Only then does Player change the track, and
                // its own seek there is the second one.
                beforeTrackChange(2);
                player.open(path);
                if (!until("a video with another subtitle track continues at its saved place", [&] {
                        return shows(place, place + 3) && track(1)["selected"].toBool();
                    }) || !arrivedInTime()) return false;
            }
            qInfo("PASS the saved place is kept");
            player.setVideoPolicy("ask");
        }
