{
            // People speak English and Spanish in this video. The steps are the same with the pretend helper as with real models,
            // which run only when asked for (PLAYER_QT_TRANSCRIPTION_TEST=several) and need a real video too.
            const bool real = kind == "several";
            const auto recording = real ? qEnvironmentVariable("PLAYER_QT_TRANSCRIPTION_VIDEO") : originalFile;
            const int limit = real ? 900000 : 12000;
            const auto name = QStringLiteral("English and Spanish · Transcribed");
            QDir folder(QFileInfo(QSettings().fileName()).dir().filePath("several languages"));
            if (!folder.mkpath(".")) return false;
            const auto video = folder.filePath("Film.mkv");
            if (QProcess::execute("ffmpeg", {"-nostdin", "-v", "error", "-i", recording, "-map", "0:v:0", "-map", "0:a:0",
                "-metadata:s:a:0", "language=eng", "-c", "copy", video}) != 0) return false;
            player.open(video);
            if (!until("a video labeled English opens without subtitles", [&] {
                return player.loaded && player.mediaPath() == QFileInfo(video).canonicalFilePath() && player.audioTracks.size() == 1 &&
                       player.subtitleTracks.isEmpty() && creation->available();
            })) return false;
            if (!player.paused) player.togglePause();
            const auto model = qEnvironmentVariable("PLAYER_QT_WHISPER_FAMILY", "base");
            if (real) {
                models->link(model, QUrl::fromLocalFile(qEnvironmentVariable("PLAYER_QT_WHISPER_MODEL")));
                if (!until("the speech model is ready", [&] { return !models->busy() && !models->resolve(model).path.isEmpty(); }, nullptr, 60000))
                    return false;
                models->setPreferred(model);
            }
            const auto readSubtitles = [](const QString &path) {
                QFile file(path);
                return file.open(QFile::ReadOnly) ? file.readAll() : QByteArray();
            };
            // What stays on this computer.
            const auto kept = [&] {
                return QDir(QFileInfo(QSettings().fileName()).dir().filePath("../transcriptions")).entryList(QDir::Files);
            };
            const auto before = kept();
            const auto start = [&] {
                if (!openDialog("audio", "en")) return false;
                creation->setLanguage("auto");
                if (!until("Player finds out which languages people speak unless someone chooses one", [&] {
                    return item("createLanguageInput")->property("displayText") == "Auto · Multi-language" && item("createStart")->isEnabled() &&
                           creation->missing()["ids"].toStringList().isEmpty();
                })) return false;
                if (!output.isEmpty() && player.subtitleTracks.isEmpty()) capture().save(output + ".several.png");
                QMetaObject::invokeMethod(item("createStart"), "clicked");
                return true;
            };
            if (!real) qputenv("PLAYER_TEST_WAIT", folder.filePath("running").toUtf8());
            if (!start() || !until("the Spanish parts are a step of their own", [&] {
                return creation->busy() && task->status() == "Transcribing the Spanish parts…" && !dialog->property("visible").toBool() &&
                       item("generationStatus")->isVisible();
            }, nullptr, limit)) { qCritical() << task->error() << task->status(); return false; }
            frame();
            if (!output.isEmpty()) capture().save(output + ".several-step.png");
            if (qEnvironmentVariableIsSet("PLAYER_TEST_QUIT")) return true;
            auto *question = root.findChild<QObject *>("leaveQuestion");
            const auto asked = [&] { return question && question->property("opened").toBool(); };
            player.showHistory();
            if (!until("the question when leaving says that it's at those parts", [&] {
                const auto line = question->property("line").toString();
                return asked() && question->property("done").toDouble() >= .8 && (line == "Transcribing the Spanish parts…" || line.endsWith("left"));
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".several-leave.png");
            keyPress(Qt::Key_Escape);
            if (!until("and staying goes on with them", [&] { return !question->property("visible").toBool() && player.loaded && creation->busy(); }))
                return false;
            QMetaObject::invokeMethod(item("generationDismiss"), "clicked");
            if (!until("cancelling there leaves nothing half finished", [&] {
                return !creation->busy() && !task->busy() && player.subtitleTracks.isEmpty() && task->resultPath().isEmpty() && kept() == before;
            })) return false;
            qunsetenv("PLAYER_TEST_WAIT");
            QElapsedTimer took;
            took.start();
            if (!start() || !until("the subtitles name both languages", [&] {
                return !creation->busy() && player.subtitleTracks.size() == 1 && selected(name) && task->resultTitle() == name && task->resultMixed();
            }, nullptr, limit)) { qCritical() << task->error() << task->status() << task->resultTitle(); return false; }
            if (real) qInfo("Created in %.0f s", took.elapsed() / 1000.);
            const auto created = task->resultPath();
            const auto lines = readSubtitles(created);
            QMetaObject::invokeMethod(dialog, "show", Q_ARG(QVariant, true));
            if (!until("the result offers to translate the rest", [&] {
                return showing() && dialog->property("resultOnly").toBool() && item("createRest")->isVisible() && item("transcriptionSave")->isVisible();
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".several-result.png");
            QMetaObject::invokeMethod(item("transcriptionSave"), "clicked");
            const auto saved = folder.filePath("Film.Transcribed.en.srt");
            if (!until("the saved file has the main language in its name", [&] {
                return task->saved() && QFileInfo(task->resultPath()) == QFileInfo(saved) && readSubtitles(saved) == lines && !lines.isEmpty() &&
                       player.subtitleTracks.size() == 1 && selected(name);
            }) || !closeDialog()) return false;
            auto *tools = root.findChild<QObject *>("tools");
            if (!tools) return false;
            click(item("ccButton"), .5);
            QQuickItem *picked = nullptr;
            if (!until("the subtitle picker names both languages", [&] {
                const auto row = QStringLiteral("track%1").arg(byTitle(name)["trackId"].toInt());
                picked = visualChild(item("createInPicker")->parentItem(), qPrintable(row));
                return tools->property("opened").toBool() && picked && picked->isVisible() && picked->property("text") == name && picked->property("highlighted").toBool() &&
                       !picked->property("contentItem").value<QQuickItem *>()->property("truncated").toBool();
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".several-picker.png");
            keyPress(Qt::Key_Escape);
            if (!until("the subtitle picker closes", [&] { return !picked->isVisible(); })) return false;
            player.chooseTrack(false, 0);
            took.restart();
            if (!start() || !until("creating them again returns the same ones", [&] {
                return !creation->busy() && QFileInfo(task->resultPath()) == QFileInfo(saved) && player.subtitleTracks.size() == 1 && selected(name);
            })) return false;
            if (real) qInfo("Created again in %lld ms", took.elapsed());
            player.open(video);
            if (!until("they keep their name when the video opens again", [&] {
                return player.loaded && player.subtitleTracks.size() == 1 && selected(name);
            })) return false;
            if (!player.paused) player.togglePause();
            if (!start() || !until("and are still the same ones", [&] {
                return !creation->busy() && QFileInfo(task->resultPath()) == QFileInfo(saved) && player.subtitleTracks.size() == 1;
            })) return false;
            QMetaObject::invokeMethod(dialog, "show", Q_ARG(QVariant, true));
            if (!until("the rest can still be translated", [&] { return showing() && item("createRest")->isVisible(); })) return false;
            QMetaObject::invokeMethod(item("createRestTranslate"), "clicked");
            if (!until("translating the rest starts from these subtitles", [&] {
                return !dialog->property("resultOnly").toBool() && creation->target() == "en" && creation->source() == byTitle(name)["key"] &&
                       creation->plan() == "Player will translate the parts that aren’t in English." && item("createStart")->isEnabled() &&
                       creation->missing()["ids"].toStringList() == QStringList{"index"};
            })) { qCritical() << creation->target() << creation->source() << creation->plan() << creation->missing(); return false; }
            if (!output.isEmpty()) capture().save(output + ".several-rest.png");
            if (real) {
                auto *translators = qobject_cast<TranscriptionModels *>(context->contextProperty("translationModels").value<QObject *>());
                translators->link("index", QUrl::fromLocalFile(qEnvironmentVariable("PLAYER_QT_TRANSLATION_MODEL")));
                if (!until("the translation model is ready", [&] { return !translators->busy() && translators->resolve("index").current(); }, nullptr, 180000))
                    return false;
                took.restart();
                QMetaObject::invokeMethod(item("createStart"), "clicked");
                const auto whole = QStringLiteral("English · Translated from Spanish");
                if (!until("both subtitles stay, and the translation is on", [&] {
                    return !creation->busy() && player.subtitleTracks.size() == 2 && selected(whole) && !byTitle(name).isEmpty();
                }, nullptr, limit)) { qCritical() << creation->error() << player.subtitleTracks; return false; }
                qInfo("Translated in %.0f s", took.elapsed() / 1000.);
                if (const auto copies = qEnvironmentVariable("PLAYER_TEST_COPIES"); !copies.isEmpty())
                    for (const auto &entry : std::as_const(player.subtitleTracks)) {
                        const auto file = entry.toMap()["external"].toString();
                        QFile::copy(file, QDir(copies).filePath(entry.toMap()["title"] == whole ? "translated.srt" : "transcribed.srt"));
                    }
            }
            if (!closeDialog()) return false;

            // Someone leaves another video at the same step, and the job does the rest without it. Leaving puts another set of jobs here.
            auto *queue = qobject_cast<SubtitleQueue *>(context->contextProperty("subtitleQueue").value<QObject *>());
            const auto another = folder.filePath("Interview.mkv"), marker = folder.filePath("going on");
            if (!queue || !QFile::copy(video, another)) return false;
            player.open(another);
            if (!until("another video opens without subtitles", [&] {
                return player.loaded && player.mediaPath() == QFileInfo(another).canonicalFilePath() && player.subtitleTracks.isEmpty() && creation->available();
            })) return false;
            if (!real) qputenv("PLAYER_TEST_WAIT", marker.toUtf8());
            double furthest = -1;
            bool back = false;
            QObject watcher;
            for (const SubtitleCreation *work : std::initializer_list<const SubtitleCreation *>{creation, &queue->work()})
                QObject::connect(work, &SubtitleCreation::changed, &watcher, [&, work] {
                    if (!work->busy()) return;
                    back |= work->overall() < furthest;
                    furthest = work->overall();
                });
            if (!start() || !until("it gets to the Spanish parts too", [&] {
                return creation->activity() == "Transcribing the Spanish parts…" && (real || QFileInfo(marker).size() > 0);
            }, nullptr, limit)) { qCritical() << creation->error() << creation->activity(); return false; }
            player.open(video);
            if (!until("another video asks first", asked)) return false;
            keyPress(Qt::Key_Return);
            if (!until("the job goes on in the background", [&] {
                return player.mediaPath() == QFileInfo(video).canonicalFilePath() && !question->property("visible").toBool() && queue->active();
            })) return false;
            if (!real && !QFile::remove(marker)) return false;
            qunsetenv("PLAYER_TEST_WAIT");
            if (!until("it finishes every step there, and the percentage never goes back", [&] {
                return !queue->active() && queue->outcome() == "1 video now has English subtitles." && !back && furthest >= .8;
            }, nullptr, limit)) { qCritical() << queue->outcome() << queue->rows() << back << furthest; return false; }
            queue->clear();
            player.open(another);
            if (!until("the video has them when it opens again", [&] {
                return player.loaded && player.mediaPath() == QFileInfo(another).canonicalFilePath() && !byTitle(name).isEmpty() &&
                       player.subtitleTracks.size() == (real ? 2 : 1);
            })) { qCritical() << player.subtitleTracks; return false; }
            if (!player.paused) player.togglePause();
}
