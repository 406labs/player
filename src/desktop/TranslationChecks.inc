{
            const auto context = qmlContext(&root);
            auto *task = qobject_cast<LocalTranslation *>(context->contextProperty("subtitleTranslation").value<QObject *>());
            auto *models = qobject_cast<TranscriptionModels *>(context->contextProperty("translationModels").value<QObject *>());
            auto *speech = qobject_cast<TranscriptionModels *>(context->contextProperty("transcriptionModels").value<QObject *>());
            auto *dialog = root.findChild<QObject *>("translatePanel");
            auto *picker = item("translateInPicker");
            auto *command = item("menuTranslate");
            if (!task || !models || !speech || !dialog || !picker || !command || task->busy() || models->busy()) return false;
            if (!player.paused) player.togglePause();
            const auto showing = [&] { return dialog->property("opened").toBool(); };
            const auto closeDialog = [&] {
                QMetaObject::invokeMethod(dialog, "close");
                return until("translation closes", [&] { return !dialog->property("visible").toBool(); });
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
                    QSettings().value("playbackSettings/subtitleLanguage") == "es" && task->preferredTarget() == "es";
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".language.png");
            QMetaObject::invokeMethod(settings, "close");
            if (!until("subtitle preferences close", [&] { return !settings->isVisible(); })) return false;
            player.chooseTrack(false, 0);
            if (!until("subtitles off never prompts for translation", [&] {
                return !task->available() && !root.property("canTranslate").toBool() && !showing();
            })) return false;
            if (!openSubtitleMenu() || !until("Subtitles hides translation without a text track", [&] {
                return !command->isVisible() && command->height() == 0 && item("menuGenerate")->isVisible();
            })) return false;
            click(item("menuFindSubtitles"), .5);
            if (!until("OpenSubtitles starts in the preferred language", [&] {
                return online->property("opened").toBool() && online->property("selectedLanguage") == spanish;
            })) return false;
            QMetaObject::invokeMethod(online, "close");
            if (!until("subtitle search closes", [&] { return !online->property("visible").toBool(); })) return false;
            player.chooseTrack(false, original);
            if (!until("translation follows English subtitle metadata with Japanese audio selected", [&] {
                return root.property("canTranslate").toBool() && task->available() && task->sourceLanguage() == "en" &&
                    QLocale::codeToLanguage(player.audioTracks[0].toMap()["lang"].toString()) == QLocale::Japanese;
            })) {
                qCritical() << task->unavailable() << task->sourceLanguage() << player.subtitleTracks << player.audioTracks;
                return false;
            }
            QMetaObject::invokeMethod(picker, "clicked");
            if (!until("translation opens in Spanish even after selecting an English source", [&] {
                return showing() && item("translationLink") && item("translationLink")->isVisible() &&
                       item("translateStart") && dialog->property("sourceCode") == "en" &&
                       dialog->property("targetCode") == "es";
            })) return false;
            dialog->setProperty("targetCode", "en");
            if (item("translateStart")->isEnabled()) return false;
            dialog->setProperty("targetCode", "fr");
            if (!item("translateStart")->isEnabled() || !closeDialog()) return false;
            if (!openSubtitleMenu() || !command->isVisible() || !command->isEnabled()) return false;
            if (!output.isEmpty()) capture().save(output + ".subtitle-menu.png");
            click(command, .5);
            if (!until("a one-time target leaves the subtitle preference intact", [&] {
                return showing() && dialog->property("targetCode") == "es" && prefs->subtitleLanguage() == spanish;
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".translate.png");
            QMetaObject::invokeMethod(item("translateStart"), "clicked");
            if (!until("download needs explicit approval before network or translation", [&] {
                return item("translationConsent") && item("translationConsent")->isVisible() && !task->busy() && !models->busy();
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
                QMetaObject::invokeMethod(&root, "openTranslation");
                if (!until("translation panel opens", showing)) return false;
                dialog->setProperty("targetCode", "es");
                if (!item("translateStart")->isEnabled()) return false;
                QMetaObject::invokeMethod(item("translateStart"), "clicked");
                return until("translation runs in the background", [&] {
                    return task->busy() && !dialog->property("visible").toBool() && item("generationStatus")->isVisible();
                });
            };
            const auto finish = [&] {
                if (!until("translation job completed", [&] { return !task->busy(); }, nullptr, fixture ? 15000 : 180000)) return false;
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
                           item("translationSave")->isVisible() && !item("translateStart")->isVisible();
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
                !player.addSubtitles(external) || !start()) return false;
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
            if (!write(generated.path, previous) || !player.attachGenerated(generated, true)) return false;
            if (!until("saved Whisper track ready with no speech model", [&] {
                return task->track().contains("Whisper") && task->sourceLanguage() == "en";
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
            QMetaObject::invokeMethod(&root, "openTranslation");
            if (!until("restored translation can be saved or translated again", [&] {
                return showing() && item("translationSave")->isVisible() && item("translationAnother")->isVisible();
            }) || !closeDialog()) return false;
            for (const auto &entry : speech->items())
                if (entry.toMap()["ready"].toBool()) return false;
            models->remove("index");
            if (!QFileInfo::exists(model)) return false;
        }
