{
            auto *task = qobject_cast<LocalTranscription *>(qmlContext(&root)->contextProperty("transcription").value<QObject *>());
            auto *models = qobject_cast<TranscriptionModels *>(qmlContext(&root)->contextProperty("transcriptionModels").value<QObject *>());
            auto *dialog = root.findChild<QObject *>("generatePanel");
            auto *choice = item("generateInPicker");
            auto *command = item("menuGenerate");
            if (!task || !models || !dialog || !choice || !command || !task->available() ||
                dialog->property("visible").toBool() || task->busy() || models->busy()) {
                qCritical("FAIL local transcription starts idle with commands available");
                return false;
            }
            const auto showing = [&] { return dialog->property("opened").toBool(); };
            const auto closeDialog = [&] {
                QMetaObject::invokeMethod(dialog, "close");
                return until("generation closes without starting a job", [&] {
                    return !dialog->property("visible").toBool() && !task->busy() && !models->busy();
                });
            };
            if (!player.paused) player.togglePause();
            auto *prefs = qmlContext(&root)->contextProperty("prefs").value<QObject *>();
            if (!prefs) return false;
            prefs->setProperty("appearance", QVariantMap{{"mode", 2}});
            QMetaObject::invokeMethod(&root, "openGeneration");
            if (!until("File opens the selected audio in the generation panel", [&] {
                return showing() && item("generationTrack") && item("generationTrack")->property("text").toString().contains(task->track());
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".generate.png");
            if (!item("generateStart")) return false;
            QMetaObject::invokeMethod(item("generateStart"), "clicked");
            if (!until("missing model waits for consent", [&] {
                return item("generationConsent") && item("generationConsent")->isVisible() && !models->busy() && !task->busy();
            }) || !closeDialog()) return false;
            QMetaObject::invokeMethod(choice, "clicked");
            if (!until("subtitle picker reopens the same panel", showing)) return false;
            QMetaObject::invokeMethod(item("manageModels"), "clicked");
            if (!until("existing models can be prepared offline", [&] {
                return item("generationModels") && item("generationModels")->isVisible();
            })) return false;
            const auto modelAction = [&](const char *name) { return visualChild(item("generationModels"), name); };
            const auto modelActionVisible = [&](const char *name) {
                auto *control = modelAction(name);
                return control && control->isVisible();
            };
            if (!output.isEmpty()) capture().save(output + ".models.png");
            click(modelAction("downloadModel-turbo"), .5);
            if (!until("only the chosen model is offered for download", [&] {
                auto *prompt = modelAction("modelConsent-turbo");
                return prompt && prompt->isVisible() && prompt->property("text").toString().contains("Turbo") &&
                       !modelAction("downloadModel-small") && !models->busy();
            })) return false;
            auto *picker = modelAction("defaultTranscriptionModelInput");
            if (!picker) return false;
            picker->forceActiveFocus(Qt::TabFocusReason);
            keyPress(Qt::Key_Up);
            if (!until("switching models drops stale consent and keeps the saved default", [&] {
                return modelActionVisible("downloadModel-small") && !modelAction("modelConsent-turbo") &&
                       dialog->property("modelId") == "small" && models->preferred() == "turbo" && !models->busy();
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
            models->refresh();
            dialog->setProperty("modelId", "large");
            if (!until("a replaced model stays ready and offers its update", [&] {
                return modelActionVisible("updateModel-large") && modelActionVisible("modelDetails-large") &&
                       models->preferred() == "turbo" && !models->busy();
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".models-update.png");
            click(modelAction("updateModel-large"), .5);
            if (!until("an update waits for consent and promises to keep a linked file", [&] {
                const auto text = modelAction("modelUpdateConsent-large")->property("text").toString();
                return text.contains("Hugging Face") && text.contains("Your linked file stays") && !models->busy();
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".models-update-consent.png");
            models->remove("large");
            if (!until("removing a replaced model returns to the preferred one", [&] {
                return dialog->property("modelId") == "turbo" && modelActionVisible("downloadModel-turbo") &&
                       QFileInfo::exists(originalFile);
            })) return false;
            if (!closeDialog()) return false;
            if (!openSubtitleMenu() || !command->isVisible() || !command->isEnabled()) return false;
            click(command, .5);
            if (!until("Subtitles opens generation", showing)) return false;
            const auto previousSize = window.size();
            prefs->setProperty("appearance", QVariantMap{{"mode", 1}});
            window.resize(330, 235);
            if (!until("generation fits a compact window", [&] {
                return dialog->property("width").toReal() <= 330 && dialog->property("height").toReal() <= 235;
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".generate-small.png");
            auto *input = item("generationLanguageInput");
            if (!input) return false;
            // macOS can restrict Tab to text fields and lists. Exercise keyboard
            // navigation with all controls enabled, then restore the platform default.
            auto *hints = QGuiApplication::styleHints();
            const auto tabs = hints->tabFocusBehavior();
            hints->setTabFocusBehavior(Qt::TabFocusAllControls);
            input->forceActiveFocus(Qt::TabFocusReason);
            keyPress(Qt::Key_Tab);
            const bool reached = until("keyboard reaches the per-job model in a compact window", [&] {
                return item("generationModelInput") && item("generationModelInput")->hasActiveFocus();
            });
            hints->setTabFocusBehavior(tabs);
            if (!reached) return false;
            auto *quality = item("generationMode");
            auto *info = item("generationModeInfo");
            auto *details = root.findChild<QObject *>("generationModeDetails");
            if (!quality || !info || !details || details->property("visible").toBool()) return false;
            QQuickItem *standard = nullptr, *enhanced = nullptr;
            for (auto *button : quality->childItems()) {
                if (button->objectName() == "segmentStandard") standard = button;
                if (button->objectName() == "segmentEnhanced") enhanced = button;
            }
            if (!standard || !enhanced) return false;
            info->forceActiveFocus(Qt::TabFocusReason);
            if (!keyPress(Qt::Key_Return) || !until("keyboard opens quality info in a compact window", [&] {
                return details->property("opened").toBool() && !dialog->property("enhanced").toBool();
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".info-small.png");
            keyPress(Qt::Key_Escape);
            if (!until("Escape dismisses only quality info", [&] {
                return showing() && !details->property("visible").toBool();
            })) return false;
            window.resize(previousSize);
            frame();
            click(enhanced, .5);
            if (!until("clicking Enhanced selects it before generation", [&] {
                return dialog->property("enhanced").toBool() && enhanced->property("active").toBool();
            })) return false;
            click(standard, .5);
            if (dialog->property("enhanced").toBool() || !closeDialog()) return false;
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
                return player.loaded && player.audioTracks.size() == 2 && player.subtitleTracks.size() == 1 && task->available();
            })) return false;
            if (!player.paused) player.togglePause();
            player.chooseTrack(true, player.audioTracks[0].toMap()["trackId"].toInt());
            QMetaObject::invokeMethod(&root, "openGeneration");
            if (!until("track choices open before generation", showing)) return false;
            dialog->setProperty("language", "yue");
            dialog->setProperty("modelId", "small");
            if (!until("incompatible model suggests a Cantonese option before a download", [&] {
                return !item("generateStart")->isEnabled() && dialog->property("issue").toString().contains("Turbo");
            })) return false;
            dialog->setProperty("language", "auto");
            models->link("small", QUrl::fromLocalFile(temp.filePath("missing.bin")));
            if (dialog->property("issue").toString().isEmpty()) return false;
            QMetaObject::invokeMethod(item("generateStart"), "clicked");
            if (!item("generationConsent")->isVisible()) return false;
            const int second = player.audioTracks[1].toMap()["trackId"].toInt();
            player.chooseTrack(true, second);
            if (!until("switching audio dismisses stale approval and restores the default model", [&] {
                return dialog->property("audioId").toInt() == second && !item("generationConsent")->isVisible() &&
                    dialog->property("modelId") == models->preferred() && dialog->property("issue").toString().isEmpty() &&
                    item("generateStart")->isEnabled() && !task->busy() && !models->busy();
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
            QMetaObject::invokeMethod(&root, "openGeneration");
            if (!until("linked model opens for this video", showing)) return false;
            QMetaObject::invokeMethod(item("manageModels"), "clicked");
            if (!until("ready files keep replacement and removal actions collapsed", [&] {
                return modelActionVisible("modelDetails-base") && !modelActionVisible("removeModel-base") &&
                       !modelActionVisible("linkModel-silero");
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".models-linked.png");
            click(modelAction("modelDetails-base"), .5);
            if (!until("file details let you relink or unlink the selected file", [&] {
                return modelActionVisible("linkModel-base") && modelActionVisible("removeModel-base") &&
                       !modelActionVisible("downloadModel-base");
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".models-details.png");
            if (!closeDialog()) return false;
            const auto byTitle = [&](const QString &name) {
                for (const auto &entry : std::as_const(player.subtitleTracks))
                    if (entry.toMap()["title"] == name) return entry.toMap();
                return QVariantMap{};
            };
            const auto selected = [&](const QString &name) { return byTitle(name)["selected"].toBool(); };
            if (fixture) {
                // Keep this helper alive until Cancel, even on slow software renderers.
                qputenv("PLAYER_TEST_WAIT", temp.filePath("running").toUtf8());
                task->start("base", false, "en");
                if (!until("progress over video with no modal", [&] {
                    return task->busy() && task->progress() >= 0 && item("generationDismiss")->isVisible() && !showing();
                })) return false;
                qunsetenv("PLAYER_TEST_WAIT");
                window.resize(330, 235);
                QMetaObject::invokeMethod(item("generationDetails"), "clicked");
                if (!until("progress and Cancel stay accessible above compact controls", [&] {
                    auto *cancel = item("generationProgressCancel");
                    if (!cancel || !cancel->isVisible() || !showing()) return false;
                    const auto point = cancel->mapToScene(QPointF());
                    return point.y() >= 0 && point.y() + cancel->height() <= window.height();
                })) return false;
                if (!output.isEmpty()) capture().save(output + ".progress.png");
                prefs->setProperty("appearance", QVariantMap{{"mode", 2}});
                window.resize(574, 383);
                frame();
                click(enhanced, .5);
                if (!showing() || quality->isEnabled() || quality->opacity() >= 1 || !info->isEnabled()
                    || details->property("visible").toBool() || dialog->property("enhanced").toBool()) {
                    qCritical("FAIL locked quality during transcription");
                    return false;
                }
                if (!output.isEmpty()) capture().save(output + ".locked.png");
                click(info, .5);
                if (!until("quality is dimmed but info still opens during transcription", [&] {
                    return task->busy() && details->property("opened").toBool() && !dialog->property("enhanced").toBool();
                })) return false;
                if (!output.isEmpty()) capture().save(output + ".info.png");
                click(info, .5);
                if (details->property("visible").toBool() || !showing()) return false;
                click(info, .5);
                if (!details->property("visible").toBool()) return false;
                QMetaObject::invokeMethod(dialog, "close");
                if (details->property("visible").toBool()) return false;
                window.resize(previousSize);
                QMetaObject::invokeMethod(item("generationDismiss"), "clicked");
                if (task->busy() || player.subtitleTracks.size() != 1 || !task->resultPath().isEmpty()) return false;
            }
            QMetaObject::invokeMethod(&root, "openGeneration");
            if (!until("ready model generates without download", [&] {
                return showing() && quality->isEnabled() && quality->opacity() == 1 &&
                    item("generateStart")->property("text") == "Generate";
            })) return false;
            dialog->setProperty("language", "en");
            QMetaObject::invokeMethod(item("generateStart"), "clicked");
            player.seek(1.5);
            player.toggleSubtitles();
            if (!until("completion keeps hidden subtitles and the prior selected track", [&] {
                return !task->busy() && !task->resultPath().isEmpty() && player.subtitleTracks.size() == 2 &&
                       !player.subtitles && !selected("Whisper Standard") && !byTitle("Whisper Standard").isEmpty();
            }, nullptr, decodeLimit)) { qCritical() << task->error() << task->status(); return false; }
            const auto cached = task->resultPath();
            task->start("base", false, "en");
            if (!until("cache hit selects the generated SRT without a duplicate", [&] {
                return task->resultPath() == cached && player.subtitleTracks.size() == 2 &&
                       player.subtitles && selected("Whisper Standard");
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
            task->saveBeside();
            if (!until("saving switches only the generated path and keeps its timing", [&] {
                return task->saved() && player.subtitleTracks.size() == 2 && selected("Whisper Standard") &&
                       qAbs(player.timing().offset - .375) < .001 &&
                       (!fixture || qAbs(player.timing().shift(5) - .45) < .001);
            })) {
                qCritical() << task->error() << task->saved() << player.subtitleTracks.size() << selected("Whisper Standard")
                            << player.timing().offset << player.timing().shift(5);
                return false;
            }
            QMetaObject::invokeMethod(&root, "openGeneration");
            if (!until("saved result stays accessible", showing)) return false;
            if (!output.isEmpty()) capture().save(output + ".generated.png");
            if (!closeDialog()) return false;
            if (bothModes) {
                task->start("base", true, "en");
                player.chooseTrack(false, 0);
                if (!until("Off survives Enhanced completion", [&] {
                    return !task->busy() && player.subtitleTracks.size() == 3 && !sync->hasTrack() &&
                           !byTitle("Whisper Enhanced").isEmpty();
                }, nullptr, decodeLimit)) { qCritical() << task->error() << task->status(); return false; }
                task->saveBeside();
                if (!task->saved() || player.subtitleTracks.size() != 3 || sync->hasTrack()) return false;
            }
            if (!original.open(QFile::ReadOnly) || original.readAll() != bytes) return false;
            original.close();
            player.open(sample);
            if (!until("reopen discovers each saved track once and preserves Off", [&] {
                return player.loaded && player.subtitleTracks.size() == (bothModes ? 3 : 2) &&
                       !byTitle("Whisper Standard").isEmpty() && (!bothModes || (!sync->hasTrack() && !byTitle("Whisper Enhanced").isEmpty()));
            })) return false;
            if (!player.paused) player.togglePause();
            player.chooseTrack(false, byTitle("Whisper Standard")["trackId"].toInt());
            if (!until("reopened generated subtitles apply timing once", [&] {
                return sync->hasCues() && selected("Whisper Standard") && qAbs(player.timing().offset - .375) < .001 &&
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
            player.showHistory();
            // Visual sync stops its FFmpeg readers asynchronously. Let the
            // event loop handle their termination before this isolated run exits.
            if (!until("subtitle readers have stopped on return to History", [&] {
                const auto readers = qApp->findChildren<QProcess *>(QString(), Qt::FindDirectChildrenOnly);
                for (const auto *reader : readers)
                    if (reader->state() != QProcess::NotRunning && QFileInfo(reader->program()).baseName() == "ffmpeg") return false;
                return !player.loaded;
            })) return false;
        }
