            // Opens videos at a saved place in every way there is, and looks at each picture that mpv hands over. None from
            // another place may show first. The pictures have their number in 11 blocks, and the episode in two more.
            const QDir folder(qEnvironmentVariable("PLAYER_QT_FIRST_PICTURE_TEST"));
            const auto episode = [&](int number) { return QFileInfo(folder.filePath(QString("Show S01E0%1.mkv").arg(number))).canonicalFilePath(); };
            constexpr double rate = 24, length = 60;
            struct Picture {
                int episode = 0, number = -1;
            };
            const auto look = [&] {
                const auto image = capture();
                const double height = qMin(video->height(), video->width() * 9 / 16), scale = height / 360;
                const QPointF corner((video->width() - 640 * scale) / 2, (video->height() - height) / 2);
                // Red, green or blue, and nothing else, since History can be light.
                const auto at = [&](double x, double y) {
                    const auto color = image.pixelColor(video->mapToScene(corner + QPointF(x, y) * scale).toPoint());
                    const bool parts[] = {color.red() > 128, color.green() > 128, color.blue() > 128};
                    if (parts[0] + parts[1] + parts[2] != 1) return ' ';
                    return parts[0] ? 'r' : parts[1] ? 'g' : 'b';
                };
                // Black, or History.
                if (at(320, 150) != 'r' || at(320, 280) != 'b') return Picture{};
                int bits = 0;
                for (int bit = 0; bit < 13; ++bit) {
                    const char color = at(60 + 40 * bit, 220);
                    if (color == 'g') bits |= 1 << bit;
                    else if (color != 'b') return Picture{};
                }
                return Picture{bits >> 11, bits & 2047};
            };
            struct Opening {
                // Pictures from another place in the file, and how long the first right one and playback took.
                int wrong = 0, first = -1;
                double wrongFor = 0, shown = 0, plays = 0, lands = -1;
            };
            // Opens an episode and watches until it plays from there.
            const auto watch = [&](int number, double place, bool busy, const std::function<void()> &open) -> std::optional<Opening> {
                Opening found;
                QElapsedTimer clock;
                double wrongSince = -1;
                int last = -1;
                const auto now = [&] { return clock.nsecsElapsed() / 1e6; };
                QObject watcher;
                QObject::connect(&player, &Playback::mediaReady, &watcher, [&] { found.lands = player.position; });
                clock.start();
                open();
                while (clock.elapsed() < 12000 && player.error.isEmpty()) {
                    // A busy window hears late that the file has loaded.
                    if (busy && !player.loaded) QThread::msleep(100);
                    QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents | QEventLoop::WaitForMoreEvents, 2);
                    const auto seen = look();
                    if (seen.episode != number) continue;
                    if (std::abs(seen.number / rate - place) > 1) {
                        if (seen.number != last) ++found.wrong;
                        if (last < 0) wrongSince = now();
                        last = seen.number;
                        continue;
                    }
                    if (found.first < 0) {
                        found.first = seen.number;
                        found.shown = now();
                        if (wrongSince >= 0) found.wrongFor = found.shown - wrongSince;
                    }
                    if (player.loaded && !player.paused && seen.number > found.first) {
                        found.plays = now();
                        return found;
                    }
                }
                qCritical() << "FAIL an episode plays from its saved place" << number << place << player.error << player.position << found.first << found.wrong;
                return {};
            };
            const auto save = [&](const QString &path, const std::function<void(PlaybackRecord &)> &change = {}) {
                PlaybackRecord record;
                record.position = 30.5;
                record.duration = length;
                if (change) change(record);
                return PlaybackStore().save(path, record);
            };
            const auto close = [&] {
                player.showHistory();
                // The key does nothing while History still reads the folder.
                return until("History is back before the next opening", [&] {
                    return !player.loaded && look().episode == 0 && !history.loading(QFileInfo(episode(1)).absolutePath());
                });
            };
            const auto playOther = [&](int number) {
                player.openAt(episode(number), 2);
                return until("another episode plays before the next opening", [&] {
                    return player.loaded && !player.paused && player.position > 2 && player.episodes.size() == 3 && look().episode == number;
                });
            };
            struct Way {
                const char *name;
                // The episode it opens, and what is open before.
                int number, before;
                std::function<void()> open;
                std::function<void(PlaybackRecord &)> saved = {};
                double place = 30.5;
                // The computer does something else for 20 ms between Player's requests to mpv.
                bool interrupted = false;
            };
            // Stands in for the system, which sends the key.
            struct System final : DesktopMediaBackend {
                void publish(const DesktopMediaState &, bool) override {}
                void bringForward(QWindow &) override {}
            };
            DesktopMedia media(player, window, [](DesktopMedia &, QWindow &) { return std::make_unique<System>(); });
            const auto tracks = [&](PlaybackRecord &record) {
                record.audioKey = PlaybackStore::trackKey(true, 2, 2, "aac", {}, "spa", {});
                record.subtitleKey = PlaybackStore::trackKey(false, 2, 4, "subrip", {}, "spa", {});
            };
            const auto added = [&](PlaybackRecord &record) {
                record.externalSubtitles = {QFileInfo(folder.filePath("../Lines.srt")).canonicalFilePath()};
                record.subtitleKey = PlaybackStore::trackKey(false, 0, -1, {}, {}, {}, record.externalSubtitles.first());
            };
            const auto at = [](double place, double of) {
                return [=](PlaybackRecord &record) {
                    record.position = place;
                    record.duration = of;
                };
            };
            const std::vector<Way> ways{
                {"Continue Watching", 1, 0, [&] { player.open(episode(1)); }},
                {"the Play/Pause key", 1, 0, [&] {
                    player.continuation = episode(1);
                    emit player.continuationChanged();
                    media.command(MediaCommand::Toggle);
                }},
                {"a file from Finder over another one", 1, 2, [&] { player.open(episode(1)); }},
                {"Next", 2, 1, [&] { player.stepEpisode(1); }},
                {"a click in the episode list", 2, 1, [&] { player.openEpisode(1); }},
                {"a bookmark", 1, 0, [&] { player.openAt(episode(1), 30.5); }},
                {"Continue Watching with other tracks", 1, 0, [&] { player.open(episode(1)); }, tracks},
                {"Continue Watching with added subtitles", 1, 0, [&] { player.open(episode(1)); }, added},
                {"Continue Watching in a large video", 3, 0, [&] { player.open(episode(3)); }},
                {"Next with other tracks in a large video", 3, 2, [&] { player.stepEpisode(1); }, tracks},
                {"a finished video, which starts over", 1, 0, [&] { player.open(episode(1)); }, at(length, length), 0},
                {"a video that now ends before its place, which starts over", 1, 0, [&] { player.open(episode(1)); }, at(90, 120), 0},
                {"a video that now ends right after its place, which starts over", 1, 0, [&] { player.open(episode(1)); }, at(57, 120), 0},
                {"Continue Watching with other tracks, interrupted", 1, 0, [&] { player.open(episode(1)); }, tracks, 30.5, true},
                {"Continue Watching with added subtitles, interrupted", 1, 0, [&] { player.open(episode(1)); }, added, 30.5, true},
                {"Next with other tracks, interrupted", 2, 1, [&] { player.stepEpisode(1); }, tracks, 30.5, true},
            };
            int interruptions = 0;
            const auto interrupt = [&](bool wanted) {
                interruptions = 0;
                if (wanted) Playback::betweenRequests = [&] {
                    ++interruptions;
                    QThread::msleep(20);
                };
                return qScopeGuard([] { Playback::betweenRequests = {}; });
            };
            const int rounds = qMax(1, qEnvironmentVariableIntValue("PLAYER_QT_FIRST_PICTURE_ROUNDS"));
            bool right = true;
            GivenUp givenUp(player);
            int all = 0, slow = 0;
            for (const bool busy : {false, true}) for (const auto &[name, number, before, open, saved, place, interrupted] : ways) {
                int openings = 0, wrong = 0, pictures = 0;
                std::vector<double> wrongFor, shown, plays;
                for (int round = 0; round < rounds; ++round) {
                    if (before ? !playOther(before) : !close()) return false;
                    if (!save(episode(number), saved)) return false;
                    const auto normal = interrupt(interrupted);
                    givenUp.again();
                    const auto found = watch(number, place, busy, open);
                    if (!found) return false;
                    if (interrupted && !interruptions) {
                        qCritical() << "FAIL Player is interrupted between its requests to mpv" << name;
                        return false;
                    }
                    ++openings;
                    ++all;
                    slow += givenUp.again();
                    if (found->wrong) ++wrong;
                    pictures += found->wrong;
                    wrongFor.push_back(found->wrongFor);
                    shown.push_back(found->shown);
                    plays.push_back(found->plays);
                    // The picture that's on screen at that time, or one soon after where the computer is slow. The next keyframe is later.
                    if (found->first < int(place * rate) || found->first > int(place * rate) + rate / 2 || std::abs(found->lands - place) > .001) {
                        qCritical() << "FAIL a video opens exactly at its saved place" << name << found->first << found->lands;
                        right = false;
                    }
                }
                const auto middle = [](std::vector<double> values) {
                    std::sort(values.begin(), values.end());
                    return values[values.size() / 2];
                };
                const auto line = QString("%1%2: %3 of %4 openings, %5 pictures, %6 ms (longest %7), right picture after %8 ms, plays after %9 ms")
                    .arg(name, busy ? " in a busy window" : "").arg(wrong).arg(openings).arg(pictures).arg(middle(wrongFor), 0, 'f', 0)
                    .arg(*std::max_element(wrongFor.begin(), wrongFor.end()), 0, 'f', 0).arg(middle(shown), 0, 'f', 0).arg(middle(plays), 0, 'f', 0);
                if (wrong) {
                    qCritical().noquote() << "FAIL a picture from another place shows first with" << line;
                    right = false;
                } else qInfo().noquote() << "PASS no picture from another place shows first with" << line;
            }
            if (!right) return false;
            // Leaves room for a slow computer.
            if (qmlContext(&root)->contextProperty("prefs").value<QObject *>()->property("softwareVideo").toBool()) {
                const bool taken = slow * 4 <= all;
                (taken ? qInfo() : qCritical()) << (taken ? "PASS" : "FAIL") << "software video opens without waiting for the window. mpv gave up in" << slow << "of" << all << "openings";
                if (!taken) return false;
            }

            // The same for a jump right after another one, with a change of tracks in between. mpv then gets the first jump
            // again, together with the change. In the last ways mpv is late, so it gets that one and the second jump
            // together. In one of them it's late from the start, so that the change could overtake the first jump.
            mpv_stream_cb_add_ro(player.handle(), "late", nullptr, [](void *, char *, mpv_stream_cb_info *file) -> int {
                QThread::msleep(50);
                file->read_fn = [](void *, char *, uint64_t) -> int64_t { return 0; };
                file->close_fn = [](void *) {};
                return 0;
            });
            const auto delay = [&] {
                const char *file[] = {"load-input-conf", "late://", nullptr};
                mpv_command_async(player.handle(), 0, file);
            };
            for (const QString way : {"at once", "interrupted", "late", "overtaken"}) for (int round = 0; round < 3 * rounds; ++round) {
                if (!playOther(2) || !playOther(1)) return false;
                const auto normal = interrupt(way == "interrupted");
                if (way == "late" || way == "overtaken") Playback::betweenRequests = [&, before = way == "overtaken"] {
                    ++interruptions;
                    if (before) QThread::msleep(20);
                    delay();
                };
                const bool first = player.audioTracks.at(0).toMap()["selected"].toBool();
                if (way == "overtaken") delay();
                player.seek(20.5);
                player.chooseTrack(true, first ? 2 : 1);
                player.seek(45.5);
                QList<double> wrong;
                bool there = false;
                if (!until("a jump after a change of tracks lands", [&] {
                    const auto seen = look();
                    const double time = seen.number / rate;
                    if (seen.episode != 1) return false;
                    if (time > 45.4 && time < 46.5) there = true;
                    // What played before, or where the first jump goes.
                    else if ((there || time > 5) && std::abs(time - 21) > .6 && !wrong.contains(time)) wrong << time;
                    return there && player.position > 45.6;
                })) return false;
                // After the change and after the drop. More would be a jump sent twice, or one that drops what mpv has read.
                if (!wrong.isEmpty() || (way != "at once" && interruptions != 2)) {
                    qCritical() << "FAIL no picture from another place shows with a jump after a change of tracks" << way << wrong << interruptions;
                    return false;
                }
            }
            qInfo("PASS no picture from another place shows with a jump after a change of tracks");

            // This download stopped before its saved place. The last picture there is shows, and nothing before it.
            const auto cut = QFileInfo(folder.filePath("../Cut/Show S01E01.mkv")).canonicalFilePath();
            int earliest = 2048, latest = -1;
            if (!close() || !save(cut)) return false;
            player.open(cut);
            if (!until("a video without data at its place stops at its last picture", [&] {
                if (const auto seen = look(); seen.episode == 1) {
                    earliest = qMin(earliest, seen.number);
                    latest = seen.number;
                }
                return player.loaded && player.paused && latest >= 0 && std::abs(latest / rate - player.position) < 1;
            })) return false;
            if (earliest < latest - 2 || latest < 15 * rate || latest > 28 * rate || PlaybackStore().load(cut).watched()) {
                qCritical() << "FAIL a video without data at its place shows only its last picture" << earliest << latest << player.position;
                return false;
            }

            // Its sound starts at the saved place too. The left side has a tone up to 30 s, and the right side from there to 31 s.
            auto *prefs = qmlContext(&root)->contextProperty("prefs").value<QObject *>();
            QTemporaryDir sink;
            if (!sink.isValid()) return false;
            player.setVideoPolicy("never");
            player.setAudioPolicy("never");
            const auto output = [&](const char *driver) { mpv_set_property_string(player.handle(), "ao", driver); };
            const auto recording = [&] {
                char *value = mpv_get_property_string(player.handle(), "current-ao");
                const bool result = qstrcmp(value, "pcm") == 0;
                mpv_free(value);
                return result;
            };
            for (const char *sound : {"off", "bass"}) for (const char *name : {"Video.mkv", "Song.flac"}) {
                const auto path = QFileInfo(folder.filePath(QString("../Sound/") + name)).canonicalFilePath();
                const auto recorded = sink.filePath(QString(sound) + name + ".wav");
                prefs->setProperty("equalizer", sound);
                if (!close() || !save(path)) return false;
                mpv_set_property_string(player.handle(), "audio-format", "float");
                mpv_set_property_string(player.handle(), "ao-pcm-file", recorded.toUtf8().constData());
                output("pcm");
                player.open(path);
                if (!until("a file with a saved place is recorded", [&] { return player.loaded && player.position > 32 && recording(); })) return false;
                output("null");
                if (!until("the recording ends", [&] { return !recording(); })) return false;
                QFile file(recorded);
                const auto bytes = file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
                const auto start = bytes.indexOf("data") + 8;
                float before = 0;
                int heard = 0;
                for (auto i = start; start >= 8 && i + 8 <= bytes.size(); i += 8) {
                    float sides[2];
                    std::memcpy(sides, bytes.constData() + i, 8);
                    before = qMax(before, std::abs(sides[0]));
                    heard += std::abs(sides[1]) > .01;
                }
                // Only the rest of the tone is there, half a second of it.
                if (before > .001 || heard < 21000 || heard > 25500) {
                    qCritical() << "FAIL only sound from the saved place on is heard" << name << sound << before << heard;
                    return false;
                }
            }
            qInfo("PASS only sound from the saved place on is heard");
