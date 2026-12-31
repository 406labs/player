            // Works with files on a drive while smoke.sh watches what the window's thread asks it. The drive doesn't answer
            // whenever something starts, and that never holds up the window.
            const QString drive = qEnvironmentVariable("PLAYER_QT_DRIVE_WORK_TEST");
            const auto episode = [&](int number) { return QString("%1/Show S01E0%2.mkv").arg(drive).arg(number); };
            // The checks look at the drive from another thread.
            const auto files = [&](const QString &folder) {
                QStringList found;
                std::thread([&] { found = QDir(drive + folder).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot); }).join();
                return found;
            };
            static std::atomic_bool silent = false;
            DriveQuestion::asking = [] { while (silent) QThread::msleep(2); };
            DriveQuestion::patience = 100;
            const auto answers = qScopeGuard([] { silent = false; });
            const auto starts = [&](const char *what, const auto &work) {
                silent = true;
                QElapsedTimer clock;
                clock.start();
                work();
                if (clock.elapsed() < 1500) return true;
                qCritical() << "FAIL" << what << "holds up the window" << clock.elapsed();
                return false;
            };
            const auto pass = [](int ms) {
                QElapsedTimer clock;
                clock.start();
                while (clock.elapsed() < ms) processSmokeEvents(), QThread::msleep(5);
            };
            const auto context = qmlContext(&root);
            const auto object = [&](const char *name) { return context->contextProperty(name).value<QObject *>(); };
            const auto selected = [&] { return MediaExtraction::selectedTrack(player.subtitleTracks); };
            const auto shows = [&](const QString &file) { return samePath(selected()["external"].toString(), file); };
            const auto names = [&] {
                QStringList names;
                for (const auto &track : player.subtitleTracks) names << QDir::fromNativeSeparators(track.toMap()["external"].toString()).section('/', -1);
                return names;
            };
            player.open(episode(1));
            if (!until("a video on a drive is open", [&] { return player.loaded && player.path() == episode(1) && player.position > 3 && shows(drive + "/Show S01E01.srt"); }))
                return false;
            player.togglePause();

            // Subtitles someone adds, and the ones they export.
            if (!starts("adding subtitles", [&] { player.addSubtitles(drive + "/Extra.srt"); })) return false;
            pass(100);
            if (names() != QStringList{"Show S01E01.srt"} || !player.error.isEmpty()) { qCritical() << "FAIL subtitles wait for their drive" << names() << player.error; return false; }
            silent = false;
            if (!until("added subtitles load once their drive answers", [&] { return shows(drive + "/Extra.srt"); })) return false;
            auto *sync = qobject_cast<SubtitleSync *>(object("subtitleSync"));
            sync->setActive(true);
            if (!until("their lines can be exported", [&] { return sync->hasCues(); })) return false;
            int exported = 0;
            if (!starts("exporting subtitles", [&] {
                sync->exportTo(drive + "/Synced.srt", false, [&](bool saved) { exported = saved ? 1 : -1; });
            }) || exported) return false;
            silent = false;
            if (!until("the export is saved once the drive answers", [&] { return exported == 1; }) || !files("").contains("Synced.srt")) return false;
            sync->setActive(false);

            // Pictures and clips.
            if (!starts("a screenshot", [&] { player.saveScreenshot(drive + "/Shots"); })) return false;
            pass(100);
            if (!files("/Shots").isEmpty()) return false;
            silent = false;
            if (!until("the screenshot is saved once the drive answers", [&] { return files("/Shots").size() == 1; })) return false;
            auto &clips = *qobject_cast<ClipExport *>(object("clips"));
            const auto clip = [&] { clips.quickExport("last2", ClipFormat::Audio, drive + "/Clips"); };
            const auto made = [&] { return clips.property("output").toString().section('/', -1); };
            const auto error = [&] { return clips.property("error").toString(); };
            if (!starts("a clip", clip) || !clips.running()) return false;
            clips.cancel();
            if (clips.running() || error() != "Export cancelled.") { qCritical() << "FAIL a clip that waits for its drive can be cancelled" << error(); return false; }
            silent = false;
            pass(300);
            if (clips.running() || !made().isEmpty() || !files("/Clips").isEmpty()) { qCritical() << "FAIL a cancelled clip leaves nothing behind" << files("/Clips"); return false; }
            if (!starts("another clip", clip)) return false;
            silent = false;
            if (!until("a clip is made once its drive answers", [&] { return !clips.running() && !made().isEmpty(); }) || files("/Clips") != QStringList{made()}) return false;
            const auto first = made();
            // The drive stops while FFmpeg works, and the clip waits to be put in its place.
            for (const bool cancelled : {true, false}) {
                clips.dismiss();
                clip();
                if (!until("another clip is on its way", [&] { return clips.running() && files("/Clips").size() == 2; })) return false;
                silent = true;
                if (!until("its sound is done", [&] { return clips.property("progress").toDouble() >= .98; })) return false;
                pass(1000);
                if (!clips.running() || !made().isEmpty()) { qCritical() << "FAIL a finished clip waits for its drive" << made() << error(); return false; }
                if (cancelled) clips.cancel();
                silent = false;
                if (cancelled) {
                    if (!until("a clip that is cancelled at the end goes too", [&] { return files("/Clips") == QStringList{first}; }) ||
                        clips.running() || !made().isEmpty() || error() != "Export cancelled.") return false;
                } else if (!until("a clip gets its place once its drive answers again", [&] { return !clips.running() && !made().isEmpty(); }) ||
                    made() == first || files("/Clips").size() != 2) return false;
            }
            clips.dismiss();

            // Subtitles that Player makes, from the sound and from other subtitles.
            QDir temp(QFileInfo(QSettings().fileName()).dir().path());
            QFile fixture(temp.filePath("fixture.gguf"));
            if (!fixture.open(QFile::WriteOnly) || fixture.write("fixture") != 7) return false;
            fixture.close();
            auto *speech = qobject_cast<TranscriptionModels *>(object("transcriptionModels"));
            auto *translators = qobject_cast<TranscriptionModels *>(object("translationModels"));
            speech->link("base", QUrl::fromLocalFile(fixture.fileName()));
            translators->link("index", QUrl::fromLocalFile(fixture.fileName()));
            if (!until("the models are ready", [&] { return !speech->busy() && !translators->busy() && !speech->resolve("base").path.isEmpty() && !translators->resolve("index").path.isEmpty(); }))
                return false;
            speech->setPreferred("base");
            auto *transcription = qobject_cast<LocalTranscription *>(object("transcription"));
            auto *translation = qobject_cast<LocalTranslation *>(object("subtitleTranslation"));
            const auto makes = [&](auto *task, const char *what, const auto &work, const QString &name) {
                if (!starts(what, work) || !task->busy() || !task->error().isEmpty()) return false;
                bool working = false;
                QObject stops;
                QObject::connect(task, &std::remove_pointer_t<decltype(task)>::changed, &stops, [&] {
                    if (!working && task->progress() > 0) silent = working = true;
                });
                silent = false;
                if (!until("subtitles are on their way once the drive answers", [&] { return working; })) return false;
                pass(1500);
                if (!task->busy() || !task->resultPath().isEmpty()) { qCritical() << "FAIL finished subtitles wait for the drive" << what << task->error(); return false; }
                silent = false;
                if (!until("finished subtitles are on screen once the drive answers", [&] {
                    return !task->busy() && !task->resultPath().isEmpty() && shows(task->resultPath());
                })) { qCritical() << what << task->error() << selected(); return false; }
                if (!starts("saving them beside the video", [&] { task->saveBeside(); }) || task->saved()) return false;
                silent = false;
                return until("they are saved beside the video once the drive answers", [&] { return task->saved() && shows(drive + '/' + name); }) &&
                    files("").contains(name);
            };
            player.chooseTrack(false, player.subtitleTracks.first().toMap()["trackId"].toInt());
            if (!until("the first subtitles are back", [&] { return shows(drive + "/Show S01E01.srt"); })) return false;
            if (!makes(translation, "translating subtitles", [&] { translation->start(selected(), "en", "es"); }, "Show S01E01.Translated.es.srt")) return false;
            if (!makes(transcription, "transcribing sound", [&] { transcription->start("base", false, "en"); }, "Show S01E01.Transcribed.en.srt")) return false;
            // Asked for once more, they come from the drive instead of being made again.
            player.chooseTrack(false, player.subtitleTracks.first().toMap()["trackId"].toInt());
            if (!until("other subtitles are on screen", [&] { return shows(drive + "/Show S01E01.srt"); })) return false;
            bool remade = false;
            {
                QObject stops;
                QObject::connect(transcription, &LocalTranscription::changed, &stops, [&] { remade = remade || transcription->progress() > 0; });
                if (!starts("the same subtitles again", [&] { transcription->start("base", false, "en"); }) || !transcription->busy()) return false;
                silent = false;
                if (!until("the same subtitles are back once the drive answers", [&] { return !transcription->busy() && shows(drive + "/Show S01E01.Transcribed.en.srt"); })) {
                    qCritical() << transcription->error() << selected();
                    return false;
                }
            }
            if (remade) { qCritical("FAIL subtitles that are there aren't made again"); return false; }

            // The same for a list of videos, while another one is open.
            auto *batch = qobject_cast<SubtitleBatch *>(object("subtitleBatch"));
            auto *queue = qobject_cast<SubtitleQueue *>(object("subtitleQueue"));
            const auto only = [&] { return queue->items().value(0); };
            if (!starts("choosing videos", [&] { batch->open({episode(3)}); }) || !batch->reading()) return false;
            silent = false;
            if (!until("a chosen video is read once its drive answers", [&] { return !batch->reading() && batch->rows().size() == 1; })) return false;
            batch->setTarget("en");
            batch->setSource("audio");
            batch->setLanguage("en");
            if (!until("it will get subtitles", [&] { return batch->count() == 1; })) { qCritical() << batch->issue() << batch->summary(); return false; }
            if (!starts("making subtitles for a list", [&] { batch->start(); pass(200); }) || only().state != SubtitleQueue::State::Working) return false;
            silent = false;
            if (!until("a video in the list gets its subtitles", [&] { return !queue->active(); }) || only().state != SubtitleQueue::State::Ready || !queue->unsaved()) {
                qCritical() << int(only().state) << only().note;
                return false;
            }
            if (!starts("saving them beside their videos", [&] { queue->saveBeside(); }) || !queue->unsaved()) return false;
            silent = false;
            if (!until("they are saved beside their videos once the drive answers", [&] { return !queue->unsaved(); }) || !files("").contains("Show S01E03.Transcribed.en.srt")) return false;
            player.open(episode(3));
            if (!until("a video from the list has them", [&] { return player.loaded && player.path() == episode(3) && names().contains("Show S01E03.Transcribed.en.srt"); })) {
                qCritical() << names();
                return false;
            }

            // What History does with a folder. A file manager doesn't open here.
            QQmlComponent opener(qmlEngine(&root));
            opener.setData("import QtQml\nQtObject { property string shown; function show(place: url) { shown = place } }", {});
            const std::unique_ptr<QObject> manager(opener.create());
            if (!manager) { qCritical() << opener.errors(); return false; }
            QDesktopServices::setUrlHandler("file", manager.get(), "show");
            const auto system = qScopeGuard([] { QDesktopServices::unsetUrlHandler("file"); });
            const auto shown = [&] { return QUrl(manager->property("shown").toString()).toLocalFile(); };
            if (!starts("showing a folder", [&] { history.reveal(drive); }) || !shown().isEmpty()) return false;
            silent = false;
            if (!until("a folder is shown once its drive answers", [&] { return shown() == drive; })) return false;
            int failures = 0;
            const auto connection = QObject::connect(&history, &History::revealFailed, &history, [&] { ++failures; });
            const auto disconnects = qScopeGuard([&] { QObject::disconnect(connection); });
            if (!starts("showing a file", [&] { history.revealFile(drive + "/Gone.mkv"); }) || failures) return false;
            silent = false;
            if (!until("a missing file can't be shown", [&] { return failures == 1; })) return false;
            player.showHistory();
            int found = 0;
            const auto moved = drive + "/Moved/Show S01E03.mkv";
            // The moved copy is played just after the drive has said that it has no place yet. That one counts.
            static std::atomic_bool played;
            played = false;
            history.setVolumes([moved] {
                if (played.exchange(false)) {
                    PlaybackStore store;
                    auto record = store.load(moved);
                    record.position = 8;
                    record.duration = 12;
                    store.save(moved, record);
                }
                return mountedVolumes();
            });
            const auto volumes = qScopeGuard([&] { history.setVolumes(); });
            if (!starts("locating a folder", [&] { history.relocate(drive, drive + "/Moved", [&](bool there) { found = there ? 1 : -1; }); }) ||
                found || !history.entry(moved).isEmpty()) return false;
            played = true;
            silent = false;
            if (!until("History follows a folder once its drive answers", [&] { return found == 1 && !history.entry(moved).isEmpty() && !history.entry(episode(1)).isEmpty(); }) ||
                !history.entry(episode(3)).isEmpty()) return false;
            double place = 0;
            std::thread([&] { place = PlaybackStore().load(moved).position; }).join();
            if (played || place != 8) { qCritical() << "FAIL a file played while its folder was located keeps its place" << played << place; return false; }
            DriveQuestion::asking = {};
