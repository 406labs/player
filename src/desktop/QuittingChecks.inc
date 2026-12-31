            // Quits while a drive or someone doesn't answer. smoke.sh checks that Player ends and has kept the place.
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
            } else if (qgetenv("PLAYER_QT_QUIT_TEST") == "question") {
                // Asks whether to keep creating the video's subtitles, which takes far longer than quitting may.
                const auto object = [&](const char *name) { return qmlContext(&root)->contextProperty(name).value<QObject *>(); };
                auto *models = qobject_cast<TranscriptionModels *>(object("translationModels"));
                auto *creation = qobject_cast<SubtitleCreation *>(object("creation"));
                auto *leaving = qobject_cast<OpenSubtitles *>(object("openSubtitles"));
                const QDir folder = QFileInfo(QSettings().fileName()).dir();
                QFile model(folder.filePath("fixture.gguf"));
                if (!models || !creation || !leaving || !model.open(QFile::WriteOnly) || model.write("fixture") != 7) return false;
                model.close();
                models->link("index", QUrl::fromLocalFile(model.fileName()));
                if (!until("a model for the subtitles", [&] { return !models->busy() && models->resolve("index").current() && !player.subtitleTracks.isEmpty(); })) return false;
                qputenv("PLAYER_TEST_TRANSLATE", "hold");
                qputenv("PLAYER_TEST_TRANSLATE_MARKER", QFile::encodeName(folder.filePath("held")));
                creation->setTarget("es");
                creation->setSource(player.subtitleTracks[0].toMap()["key"].toString());
                creation->start();
                if (!until("the subtitles are on their way", [&] { return creation->progress() > 0; })) return false;
                player.showHistory();
                if (!until("the question is there", [&] { return leaving->asking(); })) return false;
                asked = true;
            } else {
                if (qgetenv("PLAYER_QT_QUIT_TEST") == "look-up") {
                    // The place before it is the one to keep.
                    const auto other = QFileInfo(originalFile).dir().filePath("Lantern Quay/Lantern Quay S01E01 First Light.mkv");
                    player.lookUp(other, 2.5);
                    if (!until("a line of another episode plays", [&] { return player.mediaPath() == other && player.lookingUp() && player.position > 3; })) return false;
                }
                // Looking for drives waits for it.
                history.setVolumes([]() -> QList<Volume> {
                    silence();
                    return {};
                });
                history.refresh();
                history.setWatching(true);
            }
            if (!until("nothing answers", [] { return asked.load(); })) return false;
            // Even what changes at the last moment is on disk before Player cleans up, as that can end at any time.
            QElapsedTimer quitting;
            QTimer::singleShot(0, qApp, [&] {
                quitting.start();
                player.setVolume(37);
                qmlContext(&root)->contextProperty("onlineSubs").value<QObject *>()->setProperty("saveBesideMedia", true);
                QCoreApplication::quit();
            });
            QCoreApplication::exec();
            if (quitting.elapsed() > 5000) { qCritical() << "FAIL quitting took" << quitting.elapsed() << "ms"; return false; }
            // A new QSettings would save what still waits, so read the file itself.
            QFile saved(QSettings().fileName());
            const auto contents = saved.open(QIODevice::ReadOnly) ? saved.readAll() : QByteArray();
            // The place is in the video's own record and in History.
            if (!contents.contains("volume=37") || !contents.contains("saveBesideMedia=true") || contents.count("position\\\":7") != 2) {
                qCritical("FAIL everything is saved before Player cleans up");
                return false;
            }
            // The episode of a look-up has no place, and isn't in History.
            static const QRegularExpression saves(R"(position\\":([1-689]|7\d))");
            for (const auto &line : contents.split('\n')) {
                if (!saves.match(QString::fromUtf8(line)).hasMatch() && !(line.startsWith("recent=") && line.contains("First Light"))) continue;
                qCritical() << "FAIL quitting keeps only the place that counts" << line;
                return false;
            }
            qInfo("PASS everything is saved before Player cleans up");
