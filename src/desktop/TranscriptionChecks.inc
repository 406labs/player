{
            const auto context = qmlContext(&root);
            auto *task = qobject_cast<LocalTranscription *>(context->contextProperty("transcription").value<QObject *>());
            auto *models = qobject_cast<TranscriptionModels *>(context->contextProperty("transcriptionModels").value<QObject *>());
            auto *creation = qobject_cast<SubtitleCreation *>(context->contextProperty("creation").value<QObject *>());
            if (!visitPage("openSettings", "settingsWindow") || !visitPage("openCreation", "createPanel")) return false;
            rightClickViewport();
            if (!until("the menu opens before its checks", [&] { return pageShown("playbackMenu"); }) ||
                !QMetaObject::invokeMethod(root.findChild<QObject *>("playbackMenu"), "close") ||
                !until("the menu closes before its checks", [&] { return !pageShown("playbackMenu"); })) return false;
            auto *dialog = root.findChild<QObject *>("createPanel");
            auto *choice = item("createInPicker");
            auto *command = item("menuCreate");
            auto *settings = item("settingsWindow");
            auto *settingsDialog = root.findChild<QObject *>("settingsDialog");
            if (!task || !models || !creation || !dialog || !choice || !command || !settings || !settingsDialog || !creation->available() ||
                dialog->property("visible").toBool() || creation->busy() || models->busy()) {
                qCritical("FAIL creating subtitles starts idle with commands available");
                return false;
            }
            const auto showing = [&] { return dialog->property("opened").toBool(); };
            const auto closeDialog = [&] {
                QMetaObject::invokeMethod(dialog, "close");
                return until("the panel closes without starting a job", [&] {
                    return !dialog->property("visible").toBool() && !creation->busy() && !models->busy();
                });
            };
            const auto openDialog = [&](const QString &source, const QString &target) {
                QMetaObject::invokeMethod(&root, "openCreation");
                if (!until("the panel opens", showing)) return false;
                creation->setTarget(target);
                creation->setSource(source);
                return creation->source() == source && creation->target() == target;
            };
            if (!player.paused) player.togglePause();
            auto *prefs = context->contextProperty("prefs").value<QObject *>();
            if (!prefs) return false;
            prefs->setProperty("appearance", QVariantMap{{"mode", 2}});
            if (!openDialog("audio", "en")) return false;
            if (!until("the panel says what it will do and how heavy it is", [&] {
                return item("createSourceInput")->property("displayText").toString().startsWith("Audio") &&
                       item("createPlan")->isVisible() && item("createEffort")->property("text").toString().contains("two heavy jobs") &&
                       item("createDownload")->isVisible() && item("createDownload")->property("text").toString().contains(creation->missing()["size"].toString()) &&
                       item("createLanguage")->isVisible() && item("createModel")->mapToScene({}).y() < item("createPlan")->mapToScene({}).y();
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".create.png");
            QMetaObject::invokeMethod(item("createStart"), "clicked");
            if (!until("one question covers every missing model", [&] {
                const auto names = creation->missing()["names"].toStringList().join(' ');
                return item("createConsent") && item("createConsent")->isVisible() && names.contains("Turbo") && names.contains("Index") &&
                       item("createStart")->property("text") == "Download and create" && !models->busy() && !creation->busy();
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".consent.png");
            QMetaObject::invokeMethod(item("createBack"), "clicked");
            if (item("createConsent")->isVisible() || !closeDialog()) return false;
            QMetaObject::invokeMethod(choice, "clicked");
            if (!until("subtitle picker reopens the same panel", showing)) return false;
            creation->setSource("audio");
            const auto quality = [&](int index) -> QQuickItem * {
                for (auto *card : item("createQualities")->childItems())
                    if (card->objectName() == QString("createQuality%1").arg(index)) return card;
                return nullptr;
            };
            if (!until("audio asks for the spoken language and the quality", [&] {
                return item("createLanguage")->isVisible() && item("createModel")->isVisible() && quality(1);
            })) return false;
            const auto usual = creation->model();
            quality(1)->forceActiveFocus(Qt::TabFocusReason);
            keyPress(Qt::Key_Space);
            if (!until("a quality card changes the model and keeps the focus", [&] {
                return creation->model() != usual && quality(1)->property("chosen").toBool() && !quality(0)->property("chosen").toBool() &&
                       quality(1)->hasActiveFocus();
            })) return false;
            keyPress(Qt::Key_Left);
            keyPress(Qt::Key_Return);
            if (!until("the arrow keys reach the other quality", [&] { return creation->model() == usual && quality(0)->hasActiveFocus(); })) return false;
            item("createTargetInput")->forceActiveFocus(Qt::OtherFocusReason);
            if (!output.isEmpty()) capture().save(output + ".options.png");
            QMetaObject::invokeMethod(item("createSettings"), "linkActivated", Q_ARG(QString, "models"));
            if (!until("the panel leads to the models in Settings", [&] {
                auto *models = item("offlineModels");
                auto *scroll = item("settingsScroll");
                if (dialog->property("visible").toBool() || !settingsDialog->property("opened").toBool() || !models || !scroll) return false;
                const auto top = models->mapToItem(scroll, QPointF()).y();
                return top >= 0 && top < scroll->height() / 2;
            })) return false;
            const auto modelAction = [&](const char *name) { return visualChild(item("offlineModels"), name); };
            const auto modelActionVisible = [&](const char *name) {
                auto *control = modelAction(name);
                return control && control->isVisible();
            };
            auto *download = modelAction("downloadModel-detector");
            if (!download) return false;
            download->forceActiveFocus(Qt::TabFocusReason);
            keyPress(Qt::Key_Space);
            auto *languages = qobject_cast<TranscriptionModels *>(context->contextProperty("languageModels").value<QObject *>());
            if (!until("the language detector asks first and says where it comes from", [&] {
                auto *prompt = modelAction("modelConsent-detector");
                const auto text = prompt ? prompt->property("text").toString() : QString();
                return prompt && prompt->isVisible() && text.contains("GitHub") && text.contains(languages->items().first().toMap()["size"].toString()) &&
                       !languages->busy();
            })) return false;
            if (!until("the question about the detector scrolls into view with its buttons", [&] {
                auto *choice = modelAction("modelConsent-detector")->parentItem();
                auto *view = item("settingsScroll");
                return choice->mapRectToItem(view, choice->boundingRect()).bottom() <= view->height();
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".detector.png");
            // Scrolls back up.
            modelAction("downloadModel-turbo")->forceActiveFocus(Qt::TabFocusReason);
            click(modelAction("downloadModel-turbo"), .5);
            if (!until("only the chosen model is offered for download", [&] {
                auto *prompt = modelAction("modelConsent-turbo");
                return prompt && prompt->isVisible() && prompt->property("text").toString().contains("Turbo") &&
                       !modelAction("downloadModel-small") && !models->busy();
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".models.png");
            auto *picker = modelAction("speechModelsChoiceInput");
            if (!picker) return false;
            picker->forceActiveFocus(Qt::TabFocusReason);
            keyPress(Qt::Key_Up);
            if (!until("switching models drops stale consent", [&] {
                return modelActionVisible("downloadModel-small") && !modelAction("modelConsent-turbo") &&
                       models->preferred() == "small" && !models->busy();
            })) return false;
            // Someone who linked a model that has since been replaced.
            {
                QSettings saved;
                const QFileInfo file(originalFile);
                saved.setValue("transcription/models/large/link", originalFile);
                saved.setValue("transcription/models/large/stamp", QString::number(file.size()) + ":" +
                               QString::number(file.lastModified().toMSecsSinceEpoch()));
                saved.setValue("transcription/models/large/digest", QByteArray(64, 'a'));
            }
            models->setPreferred("large");
            if (!until("a replaced model stays ready and offers its update", [&] {
                return modelActionVisible("updateModel-large") && modelActionVisible("modelReady-large") &&
                       models->preferred() == "large" && !models->busy();
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".models-update.png");
            click(modelAction("updateModel-large"), .5);
            if (!until("an update waits for consent and promises to keep a linked file", [&] {
                const auto text = modelAction("modelUpdateConsent-large")->property("text").toString();
                return text.contains("Hugging Face") && text.contains("Your linked file stays") && !models->busy();
            })) return false;
            {
                auto *storage = root.findChild<QObject *>("modelStorage");
                auto *total = modelAction("modelStorageTotal");
                if (!storage || !total) return false;
                auto *manage = modelAction("manageModels"), *view = item("settingsScroll");
                manage->forceActiveFocus(Qt::TabFocusReason);
                if (!until("keyboard reaches the button for all models", [&] {
                    const auto box = manage->mapRectToItem(view, manage->boundingRect());
                    return box.top() >= 0 && box.bottom() <= view->height();
                })) return false;
                if (!output.isEmpty()) capture().save(output + ".models-total.png");
                click(manage, .5);
                const auto part = [&](const char *name) { return visualChild(storage->property("contentItem").value<QQuickItem *>(), name); };
                if (!until("one dialog lists every model on this computer", [&] {
                    return storage->property("opened").toBool() && part("eraseModel-large") && !part("eraseModel-turbo") &&
                           part("modelUse-large")->property("text") == "Used by default" &&
                           part("modelPurpose-large")->property("text") == "Transcription";
                })) return false;
                if (!until("a file kept elsewhere isn't Player's storage and can only be unlinked", [&] {
                    return total->property("text").toString().endsWith("None") && part("eraseModel-large")->property("text") == "Unlink" &&
                           part("modelStorageSummary")->property("text").toString().contains("somewhere else");
                })) return false;
                if (!output.isEmpty()) capture().save(output + ".storage.png");
                click(part("closeModelStorage"), .5);
                if (!until("the X closes the storage dialog", [&] { return !storage->property("visible").toBool(); })) return false;
                click(manage, .5);
                if (!until("the storage dialog opens again", [&] { return storage->property("opened").toBool() && part("eraseModel-large"); }))
                    return false;
                // The same file in Player's own folder.
                const auto folder = QDir::cleanPath(QFileInfo(QSettings().fileName()).dir().filePath("../models"));
                const auto copy = folder + "/copy.bin";
                if (!QDir().mkpath(folder) || !QFile::copy(originalFile, copy)) return false;
                const QFileInfo file(copy);
                QSettings saved;
                const auto linkCopy = [&] {
                    saved.setValue("transcription/models/large/link", copy);
                    saved.setValue("transcription/models/large/digest", models->find("large")->sha);
                    saved.setValue("transcription/models/large/stamp", QString::number(file.size()) + ":" +
                                   QString::number(file.lastModified().toMSecsSinceEpoch()));
                    models->refresh();
                };
                linkCopy();
                if (!until("a file in Player's folder counts and can be deleted", [&] {
                    return !total->property("text").toString().endsWith("None") && part("eraseModel-large")->property("text") == "Delete…";
                })) return false;
                click(part("eraseModel-large"), .5);
                if (!until("deleting asks first and says the old model is gone for good", [&] {
                    auto *consent = part("eraseConsent-large");
                    return consent->isVisible() && consent->property("text").toString().contains("Large v3 Q5 replaced it") && QFileInfo::exists(copy);
                })) return false;
                if (!output.isEmpty()) capture().save(output + ".storage-delete.png");
                click(part("unlinkModel-large"), .5);
                if (!until("a linked file can also be unlinked and kept", [&] { return !part("eraseModel-large") && QFileInfo::exists(copy); })) return false;
                linkCopy();
                if (!until("the file comes back", [&] { return bool(part("eraseModel-large")); })) return false;
                click(part("eraseModel-large"), .5);
                if (!until("deleting asks again", [&] { return part("confirmErase-large")->isVisible(); })) return false;
                click(part("confirmErase-large"), .5);
                if (!until("deleting frees the space and empties the list", [&] {
                    return !QFileInfo::exists(copy) && QFileInfo::exists(originalFile) && !part("eraseModel-large") &&
                           total->property("text").toString().endsWith("None") && !modelAction("manageModels")->isVisible();
                })) return false;
                auto *settings = root.findChild<QObject *>("settingsDialog");
                const QPointF outside(4, window.height() / 2.);
                mouse(outside, QEvent::MouseButtonPress, Qt::LeftButton);
                mouse(outside, QEvent::MouseButtonRelease, Qt::NoButton);
                if (!until("a click outside closes the storage dialog", [&] { return !storage->property("visible").toBool(); })) return false;
                if (!settings || settings->property("filled").toBool() || !settings->property("opened").toBool()) {
                    qCritical("FAIL a click outside the storage dialog leaves Settings open");
                    return false;
                }
                qInfo("PASS a click outside the storage dialog leaves Settings open");
                saved.setValue("transcription/models/large/link", originalFile);
                const QFileInfo again(originalFile);
                saved.setValue("transcription/models/large/stamp", QString::number(again.size()) + ":" +
                               QString::number(again.lastModified().toMSecsSinceEpoch()));
                saved.setValue("transcription/models/large/digest", QByteArray(64, 'a'));
                models->setPreferred("large");
            }
            models->remove("large");
            models->setPreferred("turbo");
            if (!until("removing a replaced model leaves its file alone", [&] {
                return modelActionVisible("downloadModel-turbo") && QFileInfo::exists(originalFile);
            })) return false;
            QMetaObject::invokeMethod(settings, "close");
            if (!until("Settings closes", [&] { return !settings->isVisible(); })) return false;
            if (!openSubtitleMenu() || !command->isVisible() || !command->isEnabled()) return false;
            click(command, .5);
            if (!until("the Subtitles menu opens the panel", showing)) return false;
            const auto previousSize = window.size();
            prefs->setProperty("appearance", QVariantMap{{"mode", 1}});
            window.resize(330, 235);
            if (!until("the panel fits a compact window", [&] {
                return dialog->property("width").toReal() <= 330 && dialog->property("height").toReal() <= 235;
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".create-small.png");
            auto *input = item("createTargetInput");
            if (!input) return false;
            // macOS can restrict Tab to text fields and lists. Exercise keyboard
            // navigation with all controls enabled, then restore the platform default.
            auto *hints = QGuiApplication::styleHints();
            const auto tabs = hints->tabFocusBehavior();
            hints->setTabFocusBehavior(Qt::TabFocusAllControls);
            input->forceActiveFocus(Qt::TabFocusReason);
            keyPress(Qt::Key_Tab);
            const bool reached = until("keyboard reaches the source in a compact window", [&] {
                return item("createSourceInput")->hasActiveFocus();
            });
            hints->setTabFocusBehavior(tabs);
            if (!reached) return false;
            window.resize(previousSize);
            frame();
            if (!closeDialog()) return false;
            const auto kind = qEnvironmentVariable("PLAYER_QT_TRANSCRIPTION_TEST");
            if (kind == "missing") {
                models->link("base", QUrl::fromLocalFile(originalFile));
                if (!until("missing transcription helper reports a recovery without stopping playback", [&] {
                    return !models->busy() && models->error().contains("Reinstall Player") && player.loaded;
                })) return false;
                player.togglePause();
                const auto previous = player.position;
                return until("video keeps playing without transcription", [&] { return player.position > previous; });
            }
            const auto byTitle = [&](const QString &name) {
                for (const auto &entry : std::as_const(player.subtitleTracks))
                    if (entry.toMap()["title"] == name) return entry.toMap();
                return QVariantMap{};
            };
            const auto selected = [&](const QString &name) { return byTitle(name)["selected"].toBool(); };
            if (kind == "several") {
#include "SeveralLanguagesChecks.inc"
                return true;
            }
            if (kind != "fixture" && kind != "real") return true;
            const bool fixture = kind == "fixture";
            // Actual CPU inference can take longer than the clip in a VM.
            const int decodeLimit = fixture ? 12000 : 180000;
            // The temporary profile outlives the player and its History
            // thumbnail readers, which may still hold Sample.mkv on Windows.
            QDir temp(QFileInfo(QSettings().fileName()).dir().filePath("transcription fixture"));
            if (!temp.mkpath(".")) return false;
            const auto sample = temp.filePath("Sample.mkv");
            QFile original(temp.filePath("Sample.es.srt"));
            const QByteArray bytes("1\n00:00:01,000 --> 00:00:04,000\nHello.\n\n");
            if (!QFile::copy(originalFile, sample) || !original.open(QFile::NewOnly | QFile::WriteOnly) ||
                original.write(bytes) != bytes.size()) return false;
            original.close();
            player.open(sample);
            if (!until("two audio tracks and an existing subtitle permit local generation", [&] {
                return player.loaded && player.audioTracks.size() == 2 && player.subtitleTracks.size() == 1 && creation->available();
            })) return false;
            if (!player.paused) player.togglePause();
            player.chooseTrack(true, player.audioTracks[0].toMap()["trackId"].toInt());
            if (!openDialog("audio", "en")) return false;
            creation->setLanguage("yue");
            creation->chooseModel("small");
            if (!until("incompatible model suggests a Cantonese option before a download", [&] {
                return !item("createStart")->isEnabled() && dialog->property("issue").toString().contains("Turbo");
            })) return false;
            creation->setLanguage("en");
            QMetaObject::invokeMethod(item("createStart"), "clicked");
            if (!until("speech already in the chosen language needs only one model", [&] {
                return item("createConsent")->isVisible() && creation->missing()["ids"].toStringList() == QStringList{"small"};
            })) return false;
            const int second = player.audioTracks[1].toMap()["trackId"].toInt();
            player.chooseTrack(true, second);
            if (!until("switching audio drops the question and restores the suggestions", [&] {
                return creation->model() == models->preferred() && !creation->transcribes() && creation->language() == "es" &&
                       !item("createConsent")->isVisible() && !creation->busy() && !models->busy();
            }) || !closeDialog()) return false;
            player.chooseTrack(false, player.subtitleTracks[0].toMap()["trackId"].toInt());
            const auto model = fixture ? original.fileName() : qEnvironmentVariable("PLAYER_QT_WHISPER_MODEL");
            models->link("small", QUrl::fromLocalFile(model));
            if (!until("a mismatched model names both the detected and requested choices", [&] {
                return !models->busy() && models->errorId() == "small" && models->error().contains("Base Q5")
                    && models->error().contains("Small Q5") && models->resolve("small").path.isEmpty();
            })) return false;
            models->link("base", QUrl::fromLocalFile(model));
            if (!until("user-linked multilingual model is ready offline", [&] {
                return !models->busy() && !models->resolve("base").path.isEmpty();
            })) return false;
            models->setPreferred("base");
            const auto detector = qEnvironmentVariable("PLAYER_QT_WHISPER_DETECTOR");
            const bool bothModes = fixture || !detector.isEmpty();
            if (!fixture) {
                models->link("silero", QUrl::fromLocalFile(model));
                if (!until("a Whisper file cannot replace the exact speech detector", [&] {
                    return !models->busy() && models->errorId() == "silero" && models->error().contains("Silero v6.2.0")
                        && models->resolve("silero").path.isEmpty();
                })) return false;
            }
            if (bothModes) {
                models->link("silero", QUrl::fromLocalFile(fixture ? model : detector));
                if (!until("detector linked for Enhanced", [&] { return !models->resolve("silero").path.isEmpty(); })) return false;
            }
            QMetaObject::invokeMethod(settings, "openModels");
            if (!until("a ready model shows only its state and leaves its file to the dialog", [&] {
                return settingsDialog->property("opened").toBool() && modelActionVisible("modelReady-base") &&
                       !modelActionVisible("removeModel-base") && !modelActionVisible("linkModel-base") &&
                       !modelActionVisible("downloadModel-base") && !modelActionVisible("linkModel-silero") &&
                       modelActionVisible("manageModels");
            })) return false;
            frame();
            if (!output.isEmpty()) capture().save(output + ".models-details.png");
            QMetaObject::invokeMethod(settings, "close");
            if (!until("Settings closes again", [&] { return !settings->isVisible(); })) return false;
            if (fixture) {
                // Keep this helper alive until Cancel, even on slow software renderers.
                qputenv("PLAYER_TEST_WAIT", temp.filePath("running").toUtf8());
                if (!openDialog("audio", "en")) return false;
                creation->setLanguage("en");
                QMetaObject::invokeMethod(item("createStart"), "clicked");
                if (!until("progress over video with no modal", [&] {
                    return creation->busy() && creation->progress() >= 0 && item("generationDismiss")->isVisible() && !showing() &&
                           qobject_cast<Segments *>(context->contextProperty("segments").value<QObject *>())->isBusy();
                })) return false;
                if (!output.isEmpty()) capture().save(output + ".pill.png");
                qunsetenv("PLAYER_TEST_WAIT");
                window.resize(330, 235);
                QMetaObject::invokeMethod(item("generationDetails"), "clicked");
                if (!until("progress and Cancel stay accessible above compact controls", [&] {
                    auto *cancel = item("createProgressCancel");
                    if (!cancel || !cancel->isVisible() || !showing()) return false;
                    const auto point = cancel->mapToScene(QPointF());
                    return point.y() >= 0 && point.y() + cancel->height() <= window.height();
                })) return false;
                if (auto *closer = item("closeCreateSubtitles"); !closer || !closer->isVisible()
                    || !closer->property("label").toString().contains("continues")) {
                    qCritical("FAIL the close button says the job keeps running");
                    return false;
                }
                qInfo("PASS the close button says the job keeps running");
                if (!output.isEmpty()) capture().save(output + ".progress.png");
                prefs->setProperty("appearance", QVariantMap{{"mode", 2}});
                if (item("createTargetInput")->isEnabled() || item("createStart")->isVisible()) {
                    qCritical("FAIL choices are locked while subtitles are created");
                    return false;
                }
                click(item("closeCreateSubtitles"), .5);
                if (!until("the close button hides Create subtitles and the job keeps running", [&] {
                    return !dialog->property("visible").toBool() && creation->busy();
                })) return false;
                window.resize(previousSize);
                QMetaObject::invokeMethod(item("generationDismiss"), "clicked");
                if (creation->busy() || task->busy() || player.subtitleTracks.size() != 1 || !task->resultPath().isEmpty()) return false;
            }
            if (!openDialog("audio", "en")) return false;
            creation->setLanguage("en");
            if (!until("ready model starts without download", [&] {
                return creation->missing()["ids"].toStringList().isEmpty() && item("createStart")->property("text") == "Create";
            })) return false;
            QMetaObject::invokeMethod(item("createStart"), "clicked");
            player.seek(1.5);
            player.toggleSubtitles();
            if (!until("completion keeps hidden subtitles and the prior selected track", [&] {
                return !creation->busy() && !task->resultPath().isEmpty() && player.subtitleTracks.size() == 2 &&
                       !player.subtitles && !selected("English · Transcribed") && !byTitle("English · Transcribed").isEmpty();
            }, nullptr, decodeLimit)) { qCritical() << task->error() << task->status(); return false; }
            const auto cached = task->resultPath();
            task->start("base", false, "en");
            if (!until("cache hit selects the generated SRT without a duplicate", [&] {
                return task->resultPath() == cached && player.subtitleTracks.size() == 2 &&
                       player.subtitles && selected("English · Transcribed");
            })) return false;
            auto *sync = qobject_cast<SubtitleSync *>(qmlContext(&root)->contextProperty("subtitleSync").value<QObject *>());
            if (!sync) return false;
            sync->setActive(true);
            if (!until("generated text is readable in visual sync", [&] { return sync->hasCues(); })) return false;
            sync->shift(.375, false);
            if (fixture) {
                sync->select(1);
                sync->shift(.45, true);
                if (!until("generated track accepts a scoped timing adjustment", [&] {
                    return qAbs(player.timing().shift(5) - .45) < .001;
                })) return false;
            }
            QMetaObject::invokeMethod(dialog, "show", Q_ARG(QVariant, true));
            task->saveTo(QUrl::fromLocalFile(temp.filePath("no such folder")));
            if (!until("a failed save says so beside the result", [&] {
                return showing() && item("transcriptionSaveError") && item("transcriptionSaveError")->isVisible() && !task->saved();
            }) || !closeDialog()) return false;
            task->saveBeside();
            if (!until("saving switches only the generated path and keeps its timing", [&] {
                return task->saved() && player.subtitleTracks.size() == 2 && selected("English · Transcribed") &&
                       qAbs(player.timing().offset - .375) < .001 &&
                       (!fixture || qAbs(player.timing().shift(5) - .45) < .001);
            })) {
                qCritical() << task->error() << task->saved() << player.subtitleTracks.size() << selected("English · Transcribed")
                            << player.timing().offset << player.timing().shift(5);
                return false;
            }
            QMetaObject::invokeMethod(dialog, "show", Q_ARG(QVariant, true));
            if (!until("saved result stays accessible", [&] { return showing() && dialog->property("resultOnly").toBool(); })) return false;
            if (!output.isEmpty()) capture().save(output + ".created.png");
            if (!closeDialog()) return false;
            if (bothModes) {
                task->start("base", true, "en");
                player.chooseTrack(false, 0);
                if (!until("Off survives Enhanced completion", [&] {
                    return !task->busy() && player.subtitleTracks.size() == 3 && !sync->hasTrack() &&
                           !byTitle("English · Transcribed with extra pass").isEmpty();
                }, nullptr, decodeLimit)) { qCritical() << task->error() << task->status(); return false; }
                task->saveBeside();
                if (!task->saved() || player.subtitleTracks.size() != 3 || sync->hasTrack()) return false;
            }
            if (!original.open(QFile::ReadOnly) || original.readAll() != bytes) return false;
            original.close();
            player.open(sample);
            if (!until("reopen discovers each saved track once and preserves Off", [&] {
                return player.loaded && player.subtitleTracks.size() == (bothModes ? 3 : 2) &&
                       !byTitle("English · Transcribed").isEmpty() && (!bothModes || (!sync->hasTrack() && !byTitle("English · Transcribed with extra pass").isEmpty()));
            })) return false;
            if (!player.paused) player.togglePause();
            player.chooseTrack(false, byTitle("English · Transcribed")["trackId"].toInt());
            if (!until("reopened generated subtitles apply timing once", [&] {
                return sync->hasCues() && selected("English · Transcribed") && qAbs(player.timing().offset - .375) < .001 &&
                    (!fixture || qAbs(player.timing().shift(5) - .45) < .001);
            })) return false;
            if (fixture) {
                auto *clips = qobject_cast<ClipExport *>(qmlContext(&root)->contextProperty("clips").value<QObject *>());
                if (!clips) return false;
                clips->toggle();
                clips->adjust(false, 0.);
                clips->adjust(true, 10.);
                clips->exportTo(temp.path(), "Generated", 3, clips->property("selectedSubtitle").toInt());
                if (!until("clip export uses the generated track with delay and shift", [&] {
                    if (clips->running()) return false;
                    QFile srt(temp.filePath("Generated/Generated.srt"));
                    if (!srt.open(QFile::ReadOnly)) return false;
                    const auto data = srt.readAll();
                    return data.contains("00:00:01,375") && data.contains("00:00:05,825");
                })) return false;
                clips->toggle();
            }
            sync->setActive(false);
            if (fixture) {
#include "SeveralLanguagesChecks.inc"
            }
            player.showHistory();
            // Visual sync stops its FFmpeg readers asynchronously. Let the
            // event loop handle their termination before this isolated run exits.
            if (!until("subtitle readers have stopped on return to History", [&] {
                const QMutexLocker lock(&MediaExtraction::endingLock);
                for (const auto &old : std::as_const(MediaExtraction::ending))
                    if (QFileInfo(old.process->program()).baseName() == "ffmpeg") return false;
                return !player.loaded;
            })) return false;
        }
