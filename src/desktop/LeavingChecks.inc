            // Leaving a video while its subtitles are made.
            {
                auto *queue = qobject_cast<SubtitleQueue *>(context->contextProperty("subtitleQueue").value<QObject *>());
                auto *leaving = qobject_cast<OpenSubtitles *>(context->contextProperty("openSubtitles").value<QObject *>());
                auto *question = root.findChild<QObject *>("leaveQuestion");
                QDir folder(temp.filePath("Season 3"));
                if (!queue || !leaving || !question || !folder.mkpath(".")) return false;
                const auto episode = [&](int number) { return folder.filePath(QStringLiteral("Lanterns %1.mkv").arg(number)); };
                for (int number : {1, 2, 3}) if (!QFile::copy(sample, episode(number))) return false;
                // The stand-in for the translator works until this file is gone.
                const auto held = temp.filePath("held");
                qputenv("PLAYER_TEST_TRANSLATE", "hold");
                qputenv("PLAYER_TEST_TRANSLATE_MARKER", QFile::encodeName(held));
                // Leaving can put another set of jobs here.
                const auto job = [&] { return qobject_cast<SubtitleCreation *>(context->contextProperty("creation").value<QObject *>()); };
                const auto asked = [&] { return leaving->asking() && question->property("opened").toBool(); };
                const auto isOpen = [&](int number) { return player.loaded && player.mediaPath() == episode(number); };
                const auto opens = [&](int number) {
                    player.open(episode(number));
                    return until("an episode opens without a question", [&] { return isOpen(number) && !leaving->asking() && player.subtitleTracks.size() > 0; });
                };
                const auto chooseOriginal = [&] {
                    // Choosing one replaces the player's list.
                    const auto tracks = player.subtitleTracks;
                    for (const auto &track : tracks)
                        if (track.toMap()["external"].toString().isEmpty()) player.chooseTrack(false, track.toMap()["trackId"].toInt());
                };
                const auto creates = [&] {
                    chooseOriginal();
                    if (player.paused) player.togglePause();
                    job()->setTarget("es");
                    job()->setSource(selected().value("key").toString());
                    job()->start();
                    return until("the subtitles are on their way", [&] { return job()->progress() > 0 && QFile::exists(held) && item("generationStatus")->isVisible(); });
                };
                const auto finishes = [&] { return QFile::remove(held); };
                const auto card = [&] {
                    const auto *background = question->property("background").value<QQuickItem *>();
                    return background->mapRectToScene(QRectF(0, 0, background->width(), background->height()));
                };
                // How much of the caption is written, from 0 to 1.
                const auto written = [&] {
                    double filled = 0, all = 0;
                    QList<QQuickItem *> pending{item("leaveCaption")};
                    while (!pending.isEmpty()) {
                        const auto *part = pending.takeLast();
                        if (part->objectName() == "leaveWritten") {
                            filled += part->width();
                            all += part->parentItem()->width();
                        }
                        pending += part->childItems();
                    }
                    return all > 0 ? filled / all : -1;
                };
                const auto spoken = [&](QObject *object, QAccessible::Text text = QAccessible::Name) {
                    auto *face = QAccessible::queryAccessibleInterface(object);
                    return face ? face->text(text) : QString();
                };
                const auto percent = [&](int number) {
                    QSaveFile file(held);
                    return file.open(QFile::WriteOnly) && file.write(QByteArray::number(number)) > 0 && file.commit();
                };
                const auto made = [&] {
                    int count = 0;
                    for (const auto &track : std::as_const(player.subtitleTracks)) count += track.toMap().contains("translationId");
                    return count;
                };

                if (!opens(1) || !creates()) return false;
                player.stepEpisode(1);
                if (!until("Next asks about the subtitles first, and the video waits", [&] {
                    return asked() && isOpen(1) && player.paused && item("leaveKeep")->hasActiveFocus() && !item("generationStatus")->isVisible();
                })) return false;
                if (item("leaveTitle")->property("text") != "Keep creating subtitles?") {
                    qCritical() << "FAIL the question" << item("leaveTitle")->property("text");
                    return false;
                }
                if (!percent(64) || !until("the job goes on behind the question, which follows it", [&] {
                    return asked() && job()->progress() == .64 && question->property("done").toDouble() == .64 &&
                           std::abs(written() - .64) < .001;
                })) return false;
                if (!spoken(item("leaveStatus")).startsWith("64%, Translating to Spanish") || !spoken(question->property("contentItem").value<QObject *>(), QAccessible::Description).startsWith("50%, ")) {
                    qCritical() << "FAIL what a screen reader says" << spoken(item("leaveStatus")) << spoken(question->property("contentItem").value<QObject *>(), QAccessible::Description);
                    return false;
                }
                if (!output.isEmpty()) capture().save(output + ".leave.png");
                keyPress(Qt::Key_Escape);
                if (!until("Escape stays in the video, which plays on", [&] { return !leaving->asking() && !question->property("visible").toBool() && isOpen(1) && !player.paused && job()->busy(); }))
                    return false;
                // In picture in picture too, where the question covers most of the window.
                QMetaObject::invokeMethod(&root, "toggleCompact");
                if (!until("the video is in picture in picture", [&] { return root.property("pip").toBool(); })) return false;
                const auto regular = window.size();
                window.resize(240, 135);
                player.showHistory();
                if (!until("the question fits in a small picture in picture", [&] {
                    const auto place = card();
                    return asked() && QRectF(0, 0, root.width(), root.height()).contains(place) &&
                           item("leaveStop")->mapToScene({}).x() >= place.x() && item("promptPipHandles")->isVisible() &&
                           std::abs(written() - .64) < .001;
                })) return false;
                if (!output.isEmpty()) capture().save(output + ".leave-pip.png");
                click(item("leaveStay"), .5);
                if (!until("the X stays too", [&] { return !leaving->asking() && player.loaded && job()->busy(); })) return false;
                window.resize(regular);
                QMetaObject::invokeMethod(&root, "toggleCompact");
                if (!until("the video is back in the window", [&] { return !root.property("compact").toBool(); })) return false;

                QMetaObject::invokeMethod(&root, "toggleFullscreen");
                if (!until("full screen before the question", [&] { return root.property("fullscreen").toBool(); })) return false;
                root.setProperty("controlsIdle", true);
                if (!until("the controls are hidden", [&] { return !item("rail")->isVisible(); })) return false;
                player.showHistory();
                if (!until("the question brings the controls back in full screen", [&] { return asked() && item("rail")->isVisible() && item("rail")->opacity() == 1; })) return false;
                keyPress(Qt::Key_Escape);
                QMetaObject::invokeMethod(&root, "toggleFullscreen");
                if (!until("full screen ends after the question", [&] { return !root.property("fullscreen").toBool() && !leaving->asking(); })) return false;

                // A line of another episode asks too, and the way back brings the subtitles back.
                auto *lines = qobject_cast<LineSearch *>(context->contextProperty("lineSearch").value<QObject *>());
                const auto line = [&](int number) -> QQuickItem * {
                    QQuickItem *entry = nullptr;
                    if (auto *list = item("episodeList")) QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, entry), Q_ARG(int, number - 1));
                    const auto index = lines->index(number - 1);
                    if (!entry || lines->path(lines->data(index, LineSearch::Episode).toInt()) != episode(number) || lines->data(index, LineSearch::Time).toDouble() < 0) return nullptr;
                    return entry->property("item").value<QQuickItem *>();
                };
                root.setProperty("showEpisodes", true);
                if (!until("the episode list opens beside the job", [&] { return item("episodeSearch") && item("leftPanel")->opacity() == 1; })) return false;
                item("episodeSearch")->setProperty("text", "close the door");
                if (!until("lines are found while subtitles are made", [&] { return !lines->working() && lines->count() == 3 && line(2) && job()->busy(); })) return false;
                click(line(2), .5);
                if (!until("a line of another episode asks too", asked)) return false;
                if (!isOpen(1) || player.lookingUp()) { qCritical("FAIL the question comes before the line"); return false; }
                keyPress(Qt::Key_Escape);
                if (!until("staying isn't looking something up", [&] {
                    return !leaving->asking() && !question->property("visible").toBool() && isOpen(1) && !player.lookingUp() && job()->busy() && line(2);
                })) return false;
                click(line(2), .5);
                if (!until("the line asks again", asked)) return false;
                leaving->keep();
                if (!until("the line is shown while the subtitles go on", [&] {
                    return isOpen(2) && player.lookingUp() && player.lookedFrom()["path"] == episode(1) && queue->active() && item("lookBack")->opacity() == 1;
                })) return false;
                click(item("backToPlace"), .5);
                if (!until("the way back leads to the subtitles too", [&] { return isOpen(1) && !player.lookingUp() && job()->busy() && queue->items().isEmpty(); })) return false;
                root.setProperty("showEpisodes", false);

                player.showHistory();
                if (!until("History asks too", asked)) return false;
                keyPress(Qt::Key_Tab, Qt::ShiftModifier);
                if (!until("the other answer is one key away", [&] { return item("leaveStop")->hasActiveFocus(); })) return false;
                keyPress(Qt::Key_Return);
                if (!until("Stop goes to History without the subtitles", [&] { return !player.loaded && !leaving->asking() && !job()->busy() && !queue->active() && queue->items().isEmpty(); }))
                    return false;
                QFile::remove(held);

                // Nothing behind the question can be used, such as Skip Intro.
                qobject_cast<Segments *>(context->contextProperty("segments").value<QObject *>())->assume(episode(3), {{{0, 10}, EpisodeAudio::Kind::Intro}});
                if (!opens(3) || !creates()) return false;
                if (!player.paused) player.togglePause();
                player.seek(2);
                auto *skip = item("skipSegment");
                if (!until("Skip Intro is offered", [&] { return skip->isVisible(); })) return false;
                player.showHistory();
                if (!until("Skip Intro is gone behind the question", [&] { return asked() && !skip->isVisible() && !item("generationStatus")->isVisible(); })) return false;
                keyPress(Qt::Key_Escape);
                if (!until("both are back after the question", [&] { return !leaving->asking() && skip->isVisible() && item("generationStatus")->isVisible(); })) return false;
                player.showHistory();
                if (!until("the question is there again", asked)) return false;
                leaving->stop();
                if (!until("the job has stopped", [&] { return !player.loaded && !job()->busy(); })) return false;
                QFile::remove(held);

                // The same file again isn't somewhere else.
                if (!opens(1) || made() || !creates()) return false;
                if (!opens(1) || !until("opening the same video again keeps its job", [&] { return job()->busy() && job()->progress() > 0 && queue->items().isEmpty(); })) return false;
                player.open(episode(3));
                if (!until("another file asks too", asked)) return false;
                // The video that is open isn't somewhere else either.
                player.open(episode(1));
                if (!until("choosing the open video answers the question", [&] { return isOpen(1) && !leaving->asking() && !question->property("visible").toBool() && !player.paused && job()->busy() && queue->items().isEmpty(); }))
                    return false;
                player.open(episode(3));
                if (!until("the other file asks again", asked)) return false;
                int questions = 0;
                const auto counting = QObject::connect(leaving, &OpenSubtitles::askingChanged, [&] { ++questions; });
                player.open(episode(2));
                if (!until("a newer file waits for the same answer", [&] { return asked() && !player.opening(); }) || questions) return false;
                QObject::disconnect(counting);
                int quits = 0;
                const auto quitting = QObject::connect(context->engine(), &QQmlEngine::quit, [&] { ++quits; });
                keyPress(Qt::Key_Q, Qt::ControlModifier);
                if (!until("Player can quit without an answer", [&] { return quits == 1 && asked(); })) return false;
                QObject::disconnect(quitting);
                keyPress(Qt::Key_Return);
                if (!until("the subtitles go on in the background", [&] {
                    return isOpen(2) && !player.paused && !job()->busy() && !item("generationStatus")->isVisible() && queue->active() &&
                           queue->work().overall() == .5 && item("queueStatus")->isVisible();
                })) return false;
                if (!output.isEmpty()) capture().save(output + ".leave-kept.png");
                // This video's job waits for the other one, and can be left too.
                chooseOriginal();
                job()->setTarget("es");
                job()->setSource(selected().value("key").toString());
                job()->start();
                player.showHistory();
                if (!until("the question says that the job waits", [&] {
                    return asked() && job()->waiting() && spoken(item("leaveStatus")) == "Waiting for another video’s subtitles…" && written() == 0 &&
                           item("leaveCaption")->property("waiting").toBool();
                })) return false;
                leaving->stop();
                if (!until("only the waiting job stops", [&] { return !player.loaded && !job()->busy() && queue->active() && queue->items().size() == 1; })) return false;
                // Nothing to ask about here.
                if (!opens(1) || !until("the first video has its job back", [&] {
                    return job()->busy() && job()->progress() == .5 && queue->items().isEmpty() && !queue->active() && item("generationStatus")->isVisible() && !item("queueStatus")->isVisible();
                }) || !finishes()) return false;
                if (!until("its subtitles are switched on, as if nobody had left", [&] { return !job()->busy() && made() == 1 && selected().contains("translationId"); })) {
                    qCritical() << job()->error() << player.subtitleTracks;
                    return false;
                }

                // Nobody is there to answer when a video ends by itself.
                const auto policy = player.videoPolicy();
                player.setVideoPolicy("always");
                if (!creates()) return false;
                player.seek(player.duration - .3);
                if (!until("the next episode starts without a question", [&] { return isOpen(2) && !leaving->asking() && queue->active(); })) return false;
                player.setVideoPolicy(policy);
                if (!finishes() || !until("the subtitles are ready in the background", [&] { return !queue->active() && queue->outcome() == "1 video now has Spanish subtitles."; })) {
                    qCritical() << queue->outcome() << queue->rows();
                    return false;
                }
                queue->clear();
                if (!opens(1) || !until("they are in the video's picker", [&] { return made() == 2; })) return false;

                // The subtitles can be ready before the answer.
                if (!creates()) return false;
                player.stepEpisode(1);
                if (!until("Next asks again", asked) || !finishes()) return false;
                if (!until("without a job there is nothing to ask, and the next episode opens", [&] { return isOpen(2) && !leaving->asking() && !question->property("visible").toBool() && queue->items().isEmpty(); }))
                    return false;
                if (!opens(1) || !until("those subtitles are there too", [&] { return made() == 3; })) return false;
                qunsetenv("PLAYER_TEST_TRANSLATE");
                qunsetenv("PLAYER_TEST_TRANSLATE_MARKER");
                player.open(sample);
                if (!until("the earlier video is back after leaving others", [&] { return player.loaded && player.mediaPath() == sample; })) return false;
                if (!player.paused) player.togglePause();
            }
