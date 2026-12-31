{
            const auto context = qmlContext(&root);
            auto *task = qobject_cast<LocalTranslation *>(context->contextProperty("subtitleTranslation").value<QObject *>());
            auto *models = qobject_cast<TranscriptionModels *>(context->contextProperty("translationModels").value<QObject *>());
            auto *speech = qobject_cast<TranscriptionModels *>(context->contextProperty("transcriptionModels").value<QObject *>());
            if (!visitPage("openSettings", "settingsWindow") || !visitPage("openCreation", "createPanel") || !visitPage("openDownloads", "onlinePanel")) return false;
            rightClickViewport();
            if (!until("the menu opens before its checks", [&] { return pageShown("playbackMenu"); }) ||
                !QMetaObject::invokeMethod(root.findChild<QObject *>("playbackMenu"), "close") ||
                !until("the menu closes before its checks", [&] { return !pageShown("playbackMenu"); })) return false;
            auto *dialog = root.findChild<QObject *>("createPanel");
            auto *picker = item("createInPicker");
            auto *command = item("menuCreate");
            auto *creation = qobject_cast<SubtitleCreation *>(context->contextProperty("creation").value<QObject *>());
            if (!task || !creation || !models || !speech || !dialog || !picker || !command || task->busy() || models->busy()) return false;
            if (!player.paused) player.togglePause();
            const auto showing = [&] { return dialog->property("opened").toBool(); };
            const auto closeDialog = [&] {
                QMetaObject::invokeMethod(dialog, "close");
                return until("the panel closes", [&] { return !dialog->property("visible").toBool(); });
            };
            QDir temp(QFileInfo(QSettings().fileName()).dir().filePath("translation fixture"));
            if (!temp.mkpath(".")) return false;
            temp.setPath(temp.canonicalPath());
            const auto sample = temp.filePath("Sample.mkv");
            const auto write = [](const QString &path, const QByteArray &bytes) {
                QFile file(path);
                return file.open(QFile::WriteOnly | QFile::NewOnly) && file.write(bytes) == bytes.size() && file.flush();
            };
            const auto source = temp.filePath("source.srt");
            const QByteArray bytes("1\n00:00:01,250 --> 00:00:03,500\n- Are you ready?\n- Yes, I am.\n\n"
                                   "2\n00:00:04,500 --> 00:00:06,750\nPlease close the door.\n\n");
            if (!write(source, bytes) || QProcess::execute("ffmpeg", {"-nostdin", "-v", "error", "-i", originalFile,
                "-i", source, "-map", "0:v:0", "-map", "0:a:0", "-map", "1:s:0", "-metadata:s:a:0", "language=jpn",
                "-metadata:s:s:0", "language=eng", "-c", "copy", sample}) != 0) return false;
            player.open(sample);
            if (!until("translation fixture has one subtitle and one audio track", [&] {
                return player.loaded && player.mediaPath() == sample && player.subtitleTracks.size() == 1 && player.audioTracks.size() == 1;
            })) {
                qCritical() << player.mediaPath() << sample << player.subtitleTracks << player.audioTracks;
                return false;
            }
            if (!player.paused) player.togglePause();
            const int original = player.subtitleTracks[0].toMap()["trackId"].toInt();
            auto *prefs = qobject_cast<Preferences *>(context->contextProperty("prefs").value<QObject *>());
            auto *settings = item("settingsWindow");
            auto *settingsDialog = root.findChild<QObject *>("settingsDialog");
            auto *online = root.findChild<QObject *>("onlinePanel");
            if (!prefs || !settings || !settingsDialog || !online) return false;
            QSettings().setValue("translation/target", "fr");
            const auto spanish = prefs->subtitleLanguages().indexOf("Spanish");
            if (spanish < 0) return false;
            settings->setProperty("page", 3);
            QMetaObject::invokeMethod(settings, "open");
            if (!until("Subtitles offers the shared language preference", [&] {
                return settingsDialog->property("opened").toBool() && item("languageChoiceInput") &&
                    item("languageChoiceInput")->property("displayText") == "Automatic";
            })) return false;
            auto *language = item("languageChoiceInput");
            click(language, .5);
            auto *options = language->property("popup").value<QObject *>();
            if (!until("preferred language menu opens", [&] { return options && options->property("opened").toBool(); })) return false;
            // Automatic precedes the list of languages.
            for (int i = 0; i <= spanish; ++i) keyPress(Qt::Key_Down);
            keyPress(Qt::Key_Return);
            if (!until("choosing Spanish overrides the previous translation target", [&] {
                return !options->property("visible").toBool() && language->property("displayText") == "Spanish" &&
                    QSettings().value("playbackSettings/subtitleLanguage") == "es" && creation->target() == "es";
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".language.png");
            QMetaObject::invokeMethod(settings, "close");
            if (!until("subtitle preferences close", [&] { return !settings->isVisible(); })) return false;
            player.chooseTrack(false, 0);
            if (!until("with subtitles off the picker offers the missing language", [&] {
                return picker->property("text") == "Create Spanish subtitles…" && !showing();
            })) return false;
            if (!openSubtitleMenu() || !until("Subtitles has one command to create them", [&] {
                return command->isVisible() && command->isEnabled();
            })) return false;
            click(item("menuFindSubtitles"), .5);
            if (!until("online search starts in the preferred language", [&] {
                return online->property("opened").toBool() && online->property("selectedLanguage") == spanish;
            })) return false;
            QMetaObject::invokeMethod(online, "close");
            if (!until("subtitle search closes", [&] { return !online->property("visible").toBool(); })) return false;
            player.chooseTrack(false, original);
            if (!until("the English subtitles are the source even with Japanese audio", [&] {
                return creation->source() == player.subtitleTracks[0].toMap()["key"] && creation->language() == "en" && !creation->transcribes() &&
                    QLocale::codeToLanguage(player.audioTracks[0].toMap()["lang"].toString()) == QLocale::Japanese;
            })) {
                qCritical() << creation->source() << creation->language() << player.subtitleTracks << player.audioTracks;
                return false;
            }
            QMetaObject::invokeMethod(picker, "clicked");
            if (!until("the panel opens in Spanish from the picker", [&] {
                return showing() && item("createTargetInput")->property("displayText") == "Spanish" &&
                       item("createSourceInput")->property("displayText") == "English subtitles (in the video)" &&
                       !item("createLanguage")->isVisible() && !item("createModel")->isVisible() &&
                       item("createPlan")->property("text").toString().contains("translate the English subtitles into Spanish");
            })) return false;
            creation->setSource("audio");
            if (!until("creating from Japanese audio explains both steps", [&] {
                return item("createPlan")->property("text").toString().contains("Japanese dialogue, then translate it into Spanish");
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".both.png");
            creation->setTarget("ja");
            if (!creation->missing()["ids"].toStringList().contains("turbo") || creation->missing()["ids"].toStringList().contains("index")) return false;
            creation->setSource(player.subtitleTracks[0].toMap()["key"].toString());
            creation->setTarget("fr");
            if (!item("createStart")->isEnabled() || !closeDialog()) return false;
            if (!openSubtitleMenu() || !command->isVisible() || !command->isEnabled()) return false;
            if (!output.isEmpty()) capture().save(output + ".subtitle-menu.png");
            click(command, .5);
            if (!until("a one-time target leaves the subtitle preference intact", [&] {
                return showing() && creation->target() == "es" && prefs->subtitleLanguage() == spanish;
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".translate.png");
            // The video has English ones. The form says so, and turning them on is one click.
            const auto notice = [&](const char *part) { return item("createExisting")->property(part).toString(); };
            if (item("createExisting")->isVisible()) return false;
            creation->setTarget("en");
            if (!until("the form says that the subtitles are there and on", [&] {
                return item("createExisting")->isVisible() && notice("title") == "This video already has English subtitles, and they’re on" &&
                       notice("text").contains("inside the video file") && !item("createExistingAction")->isVisible() && !item("createPlan")->isVisible() &&
                       !item("createEffort")->isVisible() && item("createStart")->property("text") == "Create anyway" && item("createStart")->isEnabled();
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".existing.png");
            player.chooseTrack(false, 0);
            if (!until("no subtitles on screen for the form", [&] { return MediaExtraction::selectedTrack(player.subtitleTracks).isEmpty(); })) return false;
            creation->setTarget("en");
            if (!until("the form offers to turn on subtitles that are off", [&] {
                return notice("title") == "This video already has English subtitles" && item("createExistingAction")->isVisible();
            })) return false;
            QMetaObject::invokeMethod(item("createExistingAction"), "clicked");
            if (!until("turning them on closes the form", [&] {
                return !dialog->property("visible").toBool() && MediaExtraction::selectedTrack(player.subtitleTracks).value("trackId").toInt() == original;
            })) return false;
            QMetaObject::invokeMethod(&root, "openCreation");
            if (!until("the form opens again for the usual language", [&] { return showing() && creation->target() == "es" && !item("createExisting")->isVisible(); })) return false;
            if (item("createDetector")->isVisible()) return false;
            // The same subtitles without their label.
            auto bare = player.subtitleTracks[0].toMap();
            bare["lang"] = QString();
            creation->setMedia(sample, true, player.audioTracks, {bare});
            if (!until("subtitles without a language offer the detector and say what it takes", [&] {
                auto *offer = item("createDetector");
                const auto text = offer->childItems().first()->property("text").toString();
                return offer->isVisible() && item("createLanguage")->isVisible() && item("createDetectorDownload")->isEnabled() &&
                       text.contains("GitHub") && text.contains("one-time download") && creation->language() == "auto";
            })) return false;
            // Only a language that someone chose looks like a choice.
            const auto written = [&] { return item("createLanguageInput")->property("displayText").toString(); };
            if (written() != "Auto" || !item("createLanguageHint")->isVisible()) { qCritical() << "FAIL the language field starts as" << written(); return false; }
            creation->setLanguage("ja");
            if (!until("a chosen language is in the field", [&] { return written() == "Japanese" && !item("createDetector")->isVisible(); })) return false;
            creation->setLanguage("auto");
            if (!until("the field goes back to Auto", [&] { return written() == "Auto" && item("createDetector")->isVisible(); })) return false;
            if (!output.isEmpty()) capture().save(output + ".unlabeled.png");
            creation->setMedia(sample, true, player.audioTracks, player.subtitleTracks);
            if (!until("a label makes the detector unnecessary", [&] { return !item("createDetector")->isVisible() && creation->language() == "en"; })) return false;
            QMetaObject::invokeMethod(item("createStart"), "clicked");
            if (!until("download needs explicit approval before network or translation", [&] {
                return item("createConsent") && item("createConsent")->isVisible() && !creation->busy() && !models->busy() &&
                       creation->missing()["ids"].toStringList() == QStringList{"index"};
            }) || !closeDialog()) return false;
            const auto kind = qEnvironmentVariable("PLAYER_QT_TRANSLATION_TEST");
            if (kind != "real" && kind != "fixture") return true;
            const bool fixture = kind == "fixture";
            const auto model = fixture ? temp.filePath("fixture.gguf") : qEnvironmentVariable("PLAYER_QT_TRANSLATION_MODEL");
            if (fixture && !write(model, "fixture")) return false;
            models->link("index", QUrl::fromLocalFile(source));
            if (!until("wrong translation model stays unlinked", [&] {
                return !models->busy() && !models->error().isEmpty() && models->resolve("index").path.isEmpty();
            })) return false;
            models->link("index", QUrl::fromLocalFile(model));
            if (!until("verified translation model ready offline", [&] {
                return !models->busy() && models->resolve("index").current();
            }, nullptr, fixture ? 30000 : 180000)) { qCritical() << models->error(); return false; }
            player.setDelay(false, .4);
            const auto start = [&] {
                const auto source = MediaExtraction::selectedTrack(player.subtitleTracks).value("key").toString();
                QMetaObject::invokeMethod(&root, "openCreation");
                if (!until("the panel opens for translation", showing)) return false;
                creation->setTarget("es");
                creation->setSource(source);
                if (!item("createStart")->isEnabled()) return false;
                QMetaObject::invokeMethod(item("createStart"), "clicked");
                return until("translation runs in the background", [&] {
                    return task->busy() && !dialog->property("visible").toBool() && item("generationStatus")->isVisible();
                });
            };
            const auto finish = [&] {
                if (!until("translation job completed", [&] { return !creation->busy(); }, nullptr, fixture ? 15000 : 180000)) return false;
                if (task->resultPath().isEmpty() || !task->error().isEmpty()) {
                    qCritical() << "FAIL translating subtitles" << task->error();
                    return false;
                }
                return true;
            };
            const auto selected = [&] { return MediaExtraction::selectedTrack(player.subtitleTracks); };
            if (!start()) return false;
            QMetaObject::invokeMethod(item("generationDismiss"), "clicked");
            if (!until("cancel leaves only the original subtitle track", [&] {
                return !task->busy() && task->resultPath().isEmpty() && player.subtitleTracks.size() == 1 &&
                       selected().value("trackId").toInt() == original;
            })) return false;
            if (!start() || !finish()) return false;
            const auto translated = task->resultPath();
            QFile result(translated);
            if (!result.open(QFile::ReadOnly)) return false;
            const auto data = result.readAll();
            result.close();
            if (!until("separate UTF-8 subtitle keeps both turns and applies the offset once", [&] {
                return data.isValidUtf8() && data.contains("00:00:01,650 --> 00:00:03,900") && data.contains("\n– ") &&
                       data.contains("00:00:04,900 --> 00:00:07,150") && player.subtitleTracks.size() == 2 &&
                       selected().contains("translationId") && selected().value("lang") == "es" && player.timing().offset == 0;
            })) { qCritical() << data; return false; }
            if (!output.isEmpty()) {
                QMetaObject::invokeMethod(item("generationDetails"), "clicked");
                if (!until("translation result reopens from the status pill", [&] {
                    return showing() && dialog->property("resultOnly").toBool() &&
                           item("translationSave")->isVisible() && !item("createStart")->isVisible();
                })) return false;
                capture().save(output + ".translated.png");
                if (!closeDialog()) return false;
            }

            const auto existing = temp.filePath("Sample.Translated.es.srt");
            if (!write(existing, "keep")) return false;
            task->saveBeside();
            const auto saved = task->resultPath();
            const auto expected = temp.filePath("Sample.Translated (2).es.srt");
            QFile untouched(existing);
            QFile exported(expected);
            if (!until("export beside video preserves existing SRTs", [&] {
                return task->saved() && QFileInfo(saved) == QFileInfo(expected) && player.subtitleTracks.size() == 2 &&
                       QFileInfo(selected().value("external").toString()) == QFileInfo(expected);
            }) || !untouched.open(QFile::ReadOnly) || untouched.readAll() != "keep" ||
                !exported.open(QFile::ReadOnly) || exported.readAll() != data) {
                qCritical() << task->error() << task->saved() << saved << expected << player.subtitleTracks;
                return false;
            }
            untouched.close();
            exported.close();
            player.chooseTrack(false, original);
            if (!until("switching back preserves the source delay", [&] {
                return selected().value("trackId").toInt() == original && player.timing().offset == .4;
            })) return false;
            const auto external = temp.filePath("External.en.srt");
            if (!write(external, QByteArray(bytes).replace("Please close the door.", "Pass the salt.")) ||
                !addsSubtitles(player, external) || !start()) return false;
            player.chooseTrack(false, original);
            if (!finish() || !until("changing tracks during external translation preserves the viewer’s choice", [&] {
                return player.subtitleTracks.size() == 4 && selected().value("trackId").toInt() == original;
            })) return false;
            QFile externalResult(task->resultPath());
            if (!externalResult.open(QFile::ReadOnly)) return false;
            const auto externalBytes = externalResult.readAll();
            if (!externalBytes.contains("00:00:04,500 --> 00:00:06,750") ||
                (fixture && !externalBytes.contains("ES Pass the salt."))) return false;
            externalResult.close();
            GeneratedSubtitle generated;
            generated.id = "whisper-test";
            generated.language = "en";
            generated.path = generated.cache = temp.filePath("Previously generated.srt");
            generated.source = GeneratedSubtitle::fingerprint(sample, {});
            const auto previous = QByteArray(bytes).replace("Please close the door.", "See you tomorrow.");
            generated.sha = QCryptographicHash::hash(previous, QCryptographicHash::Sha256);
            if (!write(generated.path, previous)) return false;
            bool attached = false;
            player.attachGenerated(generated, true, [&attached](bool added) { attached = added; });
            if (!attached) return false;
            if (!until("saved Whisper track ready with no speech model", [&] {
                return selected().value("title") == "English · Transcribed" && selected().value("label") == "English · Transcribed";
            }) || !start() || !finish()) return false;
            QFile generatedResult(task->resultPath());
            if (!generatedResult.open(QFile::ReadOnly)) return false;
            const auto generatedBytes = generatedResult.readAll();
            if (!until("Whisper text gets its own translation and remains selectable", [&] {
                return generated.read(generated.path) == previous && player.subtitleTracks.size() == 6 &&
                       selected().contains("translationId") && generatedBytes != externalBytes &&
                       (!fixture || generatedBytes.contains("ES See you tomorrow."));
            })) return false;
            generatedResult.close();
            const auto lastPath = task->resultPath();
            player.open(originalFile);
            if (!until("a new video clears the previous result", [&] {
                return player.loaded && player.mediaPath() == originalFile && task->resultPath().isEmpty();
            })) return false;
            player.open(sample);
            if (!until("reopening restores the translated track without another job", [&] {
                return player.loaded && player.mediaPath() == sample && task->resultSelected() &&
                       task->resultPath() == lastPath && !task->busy() && player.timing().offset == 0;
            })) return false;
            if (!player.paused) player.togglePause();
            QMetaObject::invokeMethod(&root, "openCreation");
            if (!until("the form has nothing about earlier subtitles", [&] {
                return showing() && !item("translationSave")->isVisible() && item("createForm")->isVisible();
            }) || !closeDialog()) return false;
            QMetaObject::invokeMethod(item("saveCreated"), "clicked");
            if (!until("the picker offers to save a restored translation", [&] {
                return showing() && item("translationSave")->isVisible() && !item("createForm")->isVisible();
            }) || !closeDialog()) return false;
#include "QueueChecks.inc"
#include "LeavingChecks.inc"
            for (const auto &entry : speech->items())
                if (entry.toMap()["ready"].toBool()) return false;
            models->remove("index");
            if (!QFileInfo::exists(model)) return false;
        }
