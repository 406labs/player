            QTemporaryDir destination;
            if (!destination.isValid() || !player.navigation.mark(3., "Start") ||
                !player.navigation.mark(5., "End")) return false;
            clips.betweenBookmarks();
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
            clips.exportTo(destination.path(), "Cut", 3, 1);
            if (!until("export finished", [&] { return !clips.running(); })) return false;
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
            bool cancelledAtProgress = false;
            QElapsedTimer stopping;
            const auto connection = QObject::connect(&clips, &ClipExport::progressChanged, &clips, [&] {
                if (!clips.running() || cancelledAtProgress || clips.property("progress").toDouble() <= 0) return;
                cancelledAtProgress = true;
                stopping.start();
                clips.cancel();
            });
            clips.exportTo(destination.path(), "In progress", 3, 1);
            const bool stopped = until("cancelling a running export discards all staged files promptly", [&] {
                return cancelledAtProgress && !clips.running() && stopping.elapsed() < 10000 &&
                       clips.property("error").toString() == "Export cancelled." &&
                       !QFileInfo::exists(destination.filePath("In progress")) &&
                       QDir(destination.path()).entryList({".player-clip-*"}, QDir::Dirs | QDir::Hidden).isEmpty();
            });
            QObject::disconnect(connection);
            if (!stopped) return false;
            clips.toggle();
            clips.dismiss();
            player.seek(4.);
            if (!until("clip drawer closes and restores paused playback", [&] {
                return player.paused && !drawer->isVisible() && std::abs(player.position - 4.) < .1;
            })) return false;
