            // Several videos at once: the open one, one that has the subtitles already, and one that can't be read.
            {
                auto *batch = qobject_cast<SubtitleBatch *>(context->contextProperty("subtitleBatch").value<QObject *>());
                auto *queue = qobject_cast<SubtitleQueue *>(context->contextProperty("subtitleQueue").value<QObject *>());
                QDir folder(temp.filePath("Season 2"));
                if (!batch || !queue || !folder.mkpath(".")) return false;
                const auto first = folder.filePath("Clocks 1.mkv"), second = folder.filePath("Clocks 2.mkv"), third = folder.filePath("Clocks 3.mkv");
                if (!QFile::copy(sample, first) || !QFile::copy(sample, second) || !write(folder.filePath("Clocks 2.es.srt"), bytes) ||
                    !write(third, "not a video")) return false;
                player.open(first);
                if (!until("the first video of the queue is open", [&] {
                    return player.loaded && player.mediaPath() == first && player.subtitleTracks.size() == 1;
                })) return false;
                if (!player.paused) player.togglePause();
                const int watched = selected().value("trackId").toInt();
                const auto choose = [&](const QStringList &files) {
                    return QMetaObject::invokeMethod(&root, "createFor", Q_ARG(QVariant, QVariant(files))) &&
                           until("the form opens for the chosen videos", [&] { return showing() && batch->available() && !batch->reading(); });
                };
                if (!choose({third, second, first})) return false;
                if (batch->count() != 1 || !batch->summary().contains("1 from subtitles") || !batch->summary().contains("1 already in Spanish") ||
                    !batch->leftOut()["text"].toString().contains("Clocks 3")) {
                    qCritical() << "FAIL the videos for the queue" << batch->summary() << batch->leftOut() << batch->rows();
                    return false;
                }
                // The rows exist even while the list is hidden.
                const auto line = [&](int video, const char *part = "") {
                    return visualChild(item("batchVideos"), ("batchVideo" + QByteArray::number(video) + part).constData());
                };
                const auto listed = [&](int video) { return line(video) && line(video)->isVisible(); };
                if (!until("the form sums up what it would do for them", [&] {
                    return item("batchTitle")->isVisible() && item("batchTitle")->property("text") == batch->title() &&
                           item("batchSummary")->property("text") == batch->summary() && item("batchLeftOut")->isVisible() && item("createQueue")->isVisible() &&
                           item("createStart")->property("text") == "Create for 1 video" && item("createStart")->isEnabled() &&
                           item("createPlan")->property("text").toString().contains("subtitles a video already has") && !item("createEffort")->isVisible() &&
                           !item("createLanguage")->isVisible() && !listed(0);
                })) return false;
                QMetaObject::invokeMethod(item("batchList"), "clicked");
                const auto made = [&](int video) { return line(video, "Input") ? line(video, "Input")->property("displayText").toString() : QString(); };
                if (!until("the list says what each one is made from", [&] { return listed(2) && made(0) == "English subtitles"; }) ||
                    made(1) != "Already in Spanish · Skipped" || made(2) != "Can’t be read") { qCritical() << batch->rows(); return false; }
                if (!output.isEmpty()) capture().save(output + ".batch.png");
                const auto options = batch->rows()[0].toMap()["choices"].toStringList();
                batch->choose(0, int(options.size()) - 1);
                if (!until("a video can be left out", [&] { return made(0) == "Left out" && !item("createStart")->isEnabled(); })) return false;
                batch->choose(0, 0);
                if (!closeDialog() || !until("closing the form lets go of the videos", [&] { return !batch->available(); }) || queue->active()) return false;
                // The two that need nothing go in as well, so the end has something to say about them.
                queue->clear();
                queue->add({first, second, third}, {});
                auto *label = item("queueDetails");
                auto *status = item("queueStatus");
                auto *segments = qobject_cast<Segments *>(context->contextProperty("segments").value<QObject *>());
                if (!label || !status || !until("the label over the video says how far the queue is", [&] {
                    return queue->active() && segments->isBusy() && status->isVisible() && label->property("text").toString().contains("1 of 3");
                })) return false;
                if (!output.isEmpty()) capture().save(output + ".queue.png");
                if (!until("the queue finishes without the videos that don't work", [&] { return !queue->active() && !segments->isBusy(); }, nullptr, 15000))
                    return false;
                if (queue->outcome() != "1 video now has Spanish subtitles. 1 didn’t work. 1 skipped.") {
                    qCritical() << "FAIL the end of the queue" << queue->outcome() << queue->rows();
                    return false;
                }
                if (!until("subtitles from the queue are in the picker, but not switched on", [&] {
                    return player.subtitleTracks.size() == 2 && selected().value("trackId").toInt() == watched;
                })) { qCritical() << player.subtitleTracks; return false; }
                status->setProperty("resting", true);
                if (!until("the label stays and says what didn't work", [&] {
                    return status->isVisible() && status->isEnabled() && label->property("text").toString().contains("1 didn’t work");
                })) return false;
                auto *list = [&]() -> QObject * {
                    click(label, .5);
                    return until("the label opens the list", [&] {
                        auto *panel = root.findChild<QObject *>("queuePanel");
                        return panel && panel->property("opened").toBool();
                    }) ? root.findChild<QObject *>("queuePanel") : nullptr;
                }();
                if (!list || item("queueOutcome")->property("text").toString() != queue->outcome() || !item("queueSave")->isVisible()) return false;
                if (!output.isEmpty()) capture().save(output + ".queue-list.png");
                click(item("queueSave"), .5);
                if (!until("copies go next to the videos when asked", [&] {
                    return QFileInfo::exists(folder.filePath("Clocks 1.Translated.es.srt")) && !queue->unsaved() && !item("queueSave")->isVisible();
                })) { qCritical() << folder.entryList(QDir::Files) << queue->rows(); return false; }
                QMetaObject::invokeMethod(list, "close");
                if (!until("a list that was seen is done with", [&] { return queue->items().isEmpty() && !status->isVisible(); })) return false;

                // History says it too, and closing the list there doesn't stop anything.
                QMetaObject::invokeMethod(&root, "openCreation");
                if (!until("the form opens again after the queue", showing) || !closeDialog()) return false;
                models->remove("index");
                const auto fourth = folder.filePath("Clocks 4.mkv");
                if (!QFile::copy(sample, fourth)) return false;
                if (!choose({fourth})) return false;
                QMetaObject::invokeMethod(item("createStart"), "clicked");
                if (!until("the form asks before it downloads for the chosen videos", [&] {
                    return item("createConsent")->isVisible() && !models->busy() && !queue->active();
                }) || !closeDialog()) return false;
                queue->add({fourth, third}, {});
                player.showHistory();
                auto *bar = item("historyQueue");
                if (!bar || !until("a missing model pauses the queue, and History says so", [&] {
                    return !queue->paused().isEmpty() && bar->isVisible() && bar->property("text").toString().contains("paused");
                })) { qCritical() << queue->paused() << queue->rows(); return false; }
                click(bar, .5);
                if (!until("History opens the list, which asks before it downloads", [&] {
                    return list->property("opened").toBool() && item("queuePaused")->isVisible() && item("queueResume")->isVisible() && !models->busy();
                })) return false;
                QMetaObject::invokeMethod(list, "close");
                if (!until("the queue goes on without its list", [&] { return !list->property("visible").toBool(); }) || !queue->active()) return false;
                queue->stop();
                if (queue->active() || queue->failed()) return false;
                queue->clear();
                models->link("index", QUrl::fromLocalFile(model));
                if (!until("the model is back after the queue", [&] { return !models->busy() && models->resolve("index").current(); })) return false;
                player.open(sample);
                if (!until("the earlier video is back after the queue", [&] { return player.loaded && player.mediaPath() == sample; })) return false;
                if (!player.paused) player.togglePause();
            }
