            QTemporaryDir destination;
            if (!destination.isValid() || !player.navigation.mark(3., "Start") ||
                !player.navigation.mark(5., "End")) return false;
            clips.toggle();
            clips.selectBookmarks();
            auto *drawer = item("clipDrawer");
            if (!until("clip drawer opens between bookmarks and keeps video visible", [&] {
                return drawer && drawer->opacity() == 1 && drawer->height() > 180 && item("clipSubtitleChoice")->width() >= 200 &&
                    video->height() > 50 && player.paused &&
                    clips.isEditing() && clips.start() == 3. && clips.end() == 5. &&
                    clips.property("modes").toStringList().size() == 4 &&
                    clips.property("subtitles").toStringList().size() == 2;
            })) return false;
            player.navigation.removeAll();
            // Repeater delegates live in the visual tree, outside findChild().
            const auto trimHandle = [&](const char *name) -> QQuickItem * {
                auto pending = drawer->childItems();
                while (!pending.isEmpty()) {
                    auto *child = pending.takeLast();
                    if (child->objectName() == name) return child;
                    pending.append(child->childItems());
                }
                return nullptr;
            };
            auto *leftHandle = trimHandle("clipLeftHandle");
            if (!leftHandle) return false;
            clips.preview();
            if (!until("clip preview plays before trimming", [&] { return clips.previewing() && !player.paused; })) return false;
            pointer(leftHandle, .5, QEvent::MouseButtonPress);
            if (!until("holding a trim handle immediately pauses the preview", [&] {
                return !clips.previewing() && player.paused && clips.start() == 3. && clips.end() == 5.;
            })) return false;
            pointer(leftHandle, .5, QEvent::MouseButtonRelease);
            if (!keyPress(Qt::Key_Right) || !until("left trim handle moves by one frame", [&] {
                return std::abs(clips.start() - 3. - clips.property("step").toDouble()) < .001 && clips.end() == 5.;
            })) return false;
            click(trimHandle("clipRightHandle"), .5);
            if (!keyPress(Qt::Key_Left, Qt::ShiftModifier) || !until("right trim handle moves by one second", [&] {
                return std::abs(clips.end() - 4.) < .001;
            })) return false;
            clips.adjust(true, 5.);
            clips.adjust(false, 3.5);
            clips.adjust(true, 4.5);
            if (!until("trim handles snap to the current video frame", [&] {
                return std::abs(clips.start() - 3.5) < .04 && std::abs(clips.end() - 4.5) < .04;
            })) return false;
            click(item("clipPreview"), .5);
            if (!until("clip preview starts", [&] { return clips.previewing() && !player.paused; })) return false;
            if (!until("clip preview stops at the final selected frame", [&] {
                return !clips.previewing() && player.paused && std::abs(player.position - 4.5) < .12;
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".clip.png");
            const auto waits = [&] { return qobject_cast<Segments *>(qmlContext(&root)->contextProperty("segments").value<QObject *>())->isBusy(); };
            const auto notes = [] { return QDir(JobFolder::notes).entryList(QDir::Files).size(); };
            const bool idle = !waits();
            const auto before = notes();
            clips.exportTo(destination.path(), "Cut", 3, 1);
            const auto during = notes();
            if (!idle || !clips.running() || !waits()) { qCritical("FAIL no episode is prepared during an export"); return false; }
            if (!until("export finished", [&] { return !clips.running() && !waits(); })) return false;
            if (during != before + 1 || notes() != before) {
                qCritical() << "FAIL a crash during an export would leave its folder" << before << during << notes();
                return false;
            }
            QFile srt(destination.filePath("Cut/Cut.srt"));
            const auto captions = srt.open(QFile::ReadOnly) ? srt.readAll() : QByteArray();
            if (!captions.contains("00:00:00,000 --> 00:00:01,000") || !captions.contains(QStringLiteral("“café”").toUtf8()) ||
                QFileInfo(destination.filePath("Cut/Cut.mp4")).size() <= 0 ||
                QFileInfo(destination.filePath("Cut/Cut.m4a")).size() <= 0) {
                qCritical() << "FAIL separate clip files and cropped SRT" << clips.property("error");
                return false;
            }
            qInfo("PASS separate clip files and cropped SRT");
            clips.toggle();
            clips.dismiss();
            clips.toggle();
            clips.exportTo(destination.path(), "Cancelled", 0, 0);
            clips.cancel();
            if (!until("cancel leaves no partial clip", [&] {
                return !clips.running() && !QFileInfo::exists(destination.filePath("Cancelled")) &&
                       destination.isValid() && QDir(destination.path()).entryList({".player-clip-*"},
                           QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty();
            })) return false;
            clips.dismiss();
            // The sound comes first, up to a tenth of the progress, and then the picture.
            for (double reached : {0., .1}) {
                bool cancelledAtProgress = false;
                QElapsedTimer stopping;
                const auto connection = QObject::connect(&clips, &ClipExport::progressChanged, &clips, [&] {
                    if (!clips.running() || cancelledAtProgress || clips.property("progress").toDouble() <= reached) return;
                    cancelledAtProgress = true;
                    stopping.start();
                    clips.cancel();
                });
                clips.exportTo(destination.path(), "In progress", reached > 0 ? 0 : 3, 1);
                const bool stopped = until("cancelling a running export discards all staged files promptly", [&] {
                    return cancelledAtProgress && !clips.running() && stopping.elapsed() < 10000 &&
                           clips.property("error").toString() == "Export cancelled." &&
                           !QFileInfo::exists(destination.filePath("In progress")) &&
                           QDir(destination.path()).entryList({".player-clip-*"}, QDir::Dirs | QDir::Hidden).isEmpty();
                });
                QObject::disconnect(connection);
                if (!stopped) return false;
                clips.dismiss();
            }
            QList<double> steps;
            const auto moving = QObject::connect(&clips, &ClipExport::progressChanged, &clips, [&] { steps << clips.property("progress").toDouble(); });
            clips.exportTo(destination.path(), "Together", 0, 0);
            const bool together = until("export with picture and sound together finished", [&] { return !clips.running(); });
            QObject::disconnect(moving);
            if (!together) return false;
            if (!std::is_sorted(steps.cbegin(), steps.cend()) || steps.value(0) != 0 || steps.last() != 1 ||
                QDir(destination.filePath("Together")).entryList(QDir::Files | QDir::Hidden) != QStringList{"Together.mp4"}) {
                qCritical() << "FAIL one file with picture and sound" << steps << clips.property("error")
                            << QDir(destination.filePath("Together")).entryList(QDir::Files | QDir::Hidden);
                return false;
            }
            qInfo("PASS one file with picture and sound");
            clips.dismiss();
#ifndef Q_OS_WIN
            // An FFmpeg that hangs when it is asked about its AAC encoder, and works otherwise.
            const auto path = qgetenv("PATH");
            QFile hangs(destination.filePath("ffmpeg"));
            if (!hangs.open(QFile::WriteOnly) ||
                hangs.write("#!/bin/sh\ncase \"$*\" in *encoder=aac) exec sleep 60;; esac\nPATH=${PATH#*:} exec ffmpeg \"$@\"\n") < 0) return false;
            hangs.close();
            hangs.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
            qputenv("PATH", QFile::encodeName(destination.path()) + ":" + path);
            QElapsedTimer hanging;
            hanging.start();
            clips.exportTo(destination.path(), "Unanswered", 0, 0);
            const bool ended = until("export goes on when FFmpeg hangs on the encoder check", [&] { return !clips.running(); }, nullptr, 30000);
            qputenv("PATH", path);
            if (!ended) return false;
            if (hanging.elapsed() < 4500 || !clips.property("error").toString().isEmpty() ||
                !QFileInfo::exists(destination.filePath("Unanswered/Unanswered.mp4"))) {
                qCritical() << "FAIL export after a hanging encoder check" << hanging.elapsed() << clips.property("error");
                return false;
            }
            clips.dismiss();
#endif
            clips.toggle();
            clips.dismiss();
            player.seek(4.);
            if (!until("clip drawer closes and restores paused playback", [&] {
                return player.paused && !drawer->isVisible() && std::abs(player.position - 4.) < .1;
            })) return false;
            // Presets select from the playhead inside the open editor.
            const double savedDelay = player.subtitleDelay;
            player.setDelay(false, .5);
            player.seek(1.);
            if (!until("seek into the first corrected line", [&] { return std::abs(player.position - 1.) < .1; })) return false;
            clips.toggle();
            if (!until("clip editor opens for presets", [&] { return clips.isEditing() && drawer->opacity() == 1; })) return false;
            if (!until("subtitle line preset selects the line on screen", [&] {
                click(item("clipLinePreset"), .5);
                return std::abs(clips.start() - .6) < .001 && std::abs(clips.end() - 3.) < .001;
            })) return false;
            clips.scrub(3.2);
            if (!until("scrub into the gap after the line", [&] { return std::abs(player.position - 3.2) < .1 && player.paused; })) return false;
            click(item("clipLinePreset"), .5);
            if (!item("clipLinePreset")->isEnabled() || std::abs(clips.start() - .6) > .001 || std::abs(clips.end() - 3.) > .001) {
                qCritical() << "FAIL the line that just ended stays selectable in the gap after it" << clips.start() << clips.end();
                return false;
            }
            qInfo("PASS the line that just ended stays selectable in the gap after it");
            clips.scrub(4.);
            if (!until("scrub into a corrected line", [&] { return std::abs(player.position - 4.) < .1 && player.paused; })) return false;
            auto *mode = item("clipOutputChoice");
            auto *caption = item("clipSubtitleChoice");
            if (!mode || !caption) return false;
            mode->setProperty("currentIndex", 0);
            caption->setProperty("currentIndex", 0);
            if (!until("subtitle line preset selects the corrected line with its text", [&] {
                click(item("clipLinePreset"), .5);
                return std::abs(clips.start() - 3.5) < .001 && std::abs(clips.end() - 7.) < .001 &&
                       mode->property("currentIndex").toInt() == 0 && caption->property("currentIndex").toInt() == 1 &&
                       item("clipStart")->property("text") == "00:03.500";
            })) return false;
            clips.exportTo(destination.path(), "Line", 2, 1);
            if (!until("subtitle line export finished", [&] { return !clips.running(); })) return false;
            QFile line(destination.filePath("Line/Line.srt"));
            const auto lineText = line.open(QFile::ReadOnly) ? line.readAll() : QByteArray();
            if (!lineText.startsWith("1\n00:00:00,000 --> 00:00:03,500\n") || !lineText.contains(QStringLiteral("“café”").toUtf8()) ||
                lineText.contains("\n2\n") || QFileInfo(destination.filePath("Line/Line.m4a")).size() <= 0 ||
                QFileInfo::exists(destination.filePath("Line/Line.mp4"))) {
                qCritical() << "FAIL subtitle line audio and text" << lineText << clips.property("error");
                return false;
            }
            qInfo("PASS subtitle line audio and text");
            player.setDelay(false, savedDelay);
            clips.toggle();
            clips.dismiss();
            clips.toggle();
            if (!until("clip editor reopens after export", [&] { return clips.isEditing() && clips.property("output").toString().isEmpty(); })) return false;
            click(trimHandle("clipLast20"), .5);
            if (!until("last 20 seconds reach back to the start of the file", [&] {
                return clips.start() == 0. && std::abs(clips.end() - player.position) < .001 && player.position > 3.9;
            })) return false;
            clips.scrub(10.);
            if (!until("scrub to the end of the file", [&] { return std::abs(player.position - 10.) < .1; })) return false;
            click(trimHandle("clipLast10"), .5);
            if (!until("last 10 seconds end at the playhead", [&] {
                return std::abs(clips.end() - clips.start() - 10.) < .001 && std::abs(clips.end() - player.position) < .001;
            })) return false;
            clips.toggle();
            if (!until("clip drawer closes after presets", [&] { return !clips.isEditing() && !drawer->isVisible(); })) return false;
            // One-click exports skip the editor, name the clip by its start and keep playback as it was.
            player.setDelay(false, .5);
            player.seek(4.);
            if (!until("the corrected line is on screen for a one-click export", [&] {
                double shown = 0;
                return std::abs(player.position - 4.) < .1 && mpv_get_property(player.handle(), "sub-start", MPV_FORMAT_DOUBLE, &shown) >= 0 && shown == 3.;
            })) return false;
            QDir quick(destination.filePath("Quick"));
            // The line appears shortly after the seek lands.
            if (!until("one-click line export starts", [&] {
                if (!clips.running() && clips.property("output").toString().isEmpty()) clips.quickExport("line", ClipFormat::Joined, quick.path());
                return clips.running() || !clips.property("output").toString().isEmpty();
            })) return false;
            if (!until("one-click line export finished", [&] { return !clips.running() && !clips.isEditing(); })) return false;
            QFile quickLine(quick.filePath("Episode 2 0m03s/Episode 2 0m03s.srt"));
            const auto quickText = quickLine.open(QFile::ReadOnly) ? quickLine.readAll() : QByteArray();
            if (!quickText.startsWith("1\n00:00:00,000 --> 00:00:03,500\n") ||
                QFileInfo(quick.filePath("Episode 2 0m03s/Episode 2 0m03s.mp4")).size() <= 0 ||
                clips.property("output").toString() != quick.filePath("Episode 2 0m03s")) {
                qCritical() << "FAIL one-click line export" << quickText << clips.property("error") << quick.entryList();
                return false;
            }
            qInfo("PASS one-click line export");
            player.setDelay(false, savedDelay);
            clips.dismiss();
            // A range without subtitle lines still exports its media.
            player.setDelay(false, 0);
            player.seek(2.8);
            if (!until("seek into a gap between lines", [&] { return std::abs(player.position - 2.8) < .1; })) return false;
            clips.quickExport("last0.3", ClipFormat::Audio, quick.path());
            if (!until("one-click export of a gap finished", [&] { return !clips.running(); })) return false;
            const auto gap = clips.property("output").toString();
            if (!gap.endsWith("Episode 2 0m02s") || QFileInfo(gap + "/Episode 2 0m02s.m4a").size() <= 0 ||
                QDir(gap).entryList(QDir::Files | QDir::Hidden).size() != 1) {
                qCritical() << "FAIL one-click export without subtitle lines" << gap << clips.property("error") << QDir(gap).entryList(QDir::Files | QDir::Hidden);
                return false;
            }
            qInfo("PASS one-click export without subtitle lines");
            player.setDelay(false, savedDelay);
            clips.dismiss();
