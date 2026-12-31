            // Panels take room from the picture. Text has to shrink as much as the picture does, whichever panel is open and
            // whatever shape the video has, and never jump on the way.
            // Player goes by the real path. On a Mac, the way to the temporary folder has a link in it.
            const QDir folder(QFileInfo(qEnvironmentVariable("PLAYER_QT_SUBTITLE_SIZE_TEST")).canonicalFilePath());
            auto *viewport = item("videoViewport");
            auto *clips = qmlContext(&root)->contextProperty("clips").value<QObject *>();
            auto *prefs = qmlContext(&root)->contextProperty("prefs").value<QObject *>();
            auto *shell = qmlContext(&root)->contextProperty("shell").value<QObject *>();
            auto *sync = root.findChild<QObject *>("toggleVisualSync");
            QTemporaryDir shots;
            if (!viewport || !clips || !prefs || !shell || !sync || !shots.isValid()) return false;
            const QSize usual(1280, 800);
            window.resize(usual);
            // The lower half of the picture that no controls cover. On its way, an edge can lie within a row of pixels. That
            // row belongs to the controls too, which are as bright as the line in a light theme.
            const auto lowerHalf = [&] {
                const auto bounds = viewport->mapRectToScene(viewport->boundingRect());
                const double bottom = rail->isVisible() ? qMin(bounds.bottom(), rail->mapToScene({}).y()) : bounds.bottom();
                return QRect(QPoint(qCeil(bounds.left()), qCeil(bounds.center().y())),
                             QPoint(qFloor(bounds.right()) - 1, qFloor(bottom) - 1)).intersected({{}, window.size()});
            };
            // The line begins and ends with a full stroke, and half its brightness counts, so a blurred picture is as wide as a sharp one.
            const auto line = [](const QImage &image) {
                QRect box;
                for (int y = 0; y < image.height(); ++y)
                    for (int x = 0; x < image.width(); ++x) {
                        const auto pixel = image.pixelColor(x, y);
                        if (pixel.red() > 120 && pixel.green() > 120 && pixel.blue() > 120) box |= QRect(x, y, 1, 1);
                    }
                return box;
            };
            const auto shownLine = [&] { return line(capture().copy(lowerHalf())); };
            const auto picture = [&] { return qMin(viewport->width(), viewport->height() * player.videoAspect); };
            // How wide the line is next to the picture.
            const auto proportion = [&] { return shownLine().width() / picture(); };
            const auto moving = [&] { return root.property("movingPanels").toBool(); };
            const auto number = [&](const char *name) {
                double value = -1;
                mpv_get_property(player.videoHandle(), name, MPV_FORMAT_DOUBLE, &value);
                return value;
            };
            struct Panel { const char *name; const char *object; std::function<void()> toggle; };
            const std::vector<Panel> panels{
                {"sync", "visualSync", [&] { QMetaObject::invokeMethod(sync, "activated"); }},
                {"episodes", "leftPanel", [&] { root.setProperty("showEpisodes", !root.property("showEpisodes").toBool()); }},
                {"clip", "clipDrawer", [&] { QMetaObject::invokeMethod(clips, "toggle"); }},
            };
            const auto isOpen = [&](const Panel &panel) { auto *shown = item(panel.object); return shown && shown->isVisible(); };
            // The last picture has its final size once nothing changed for a moment.
            const auto settled = [&](const QString &what) {
                QElapsedTimer still;
                QRect last;
                return until(qPrintable(what), [&] {
                    const auto box = shownLine();
                    if (!still.isValid() || moving() || box != last || box.isEmpty()) still.start();
                    last = box;
                    return still.elapsed() > 200;
                });
            };
            // Opens or closes a panel. On every picture the line has the same proportion to the picture as before.
            const auto slides = [&](const Panel &panel, bool open, const QString &where) {
                const QString what = where + ": the text goes with the picture as " + panel.name + (open ? " opens" : " closes");
                const double before = proportion();
                const double height = shownLine().height() / picture();
                double least = 1, most = 1;
                const auto look = [&] {
                    const auto box = shownLine();
                    // The edge can cut the line off on the way.
                    if (box.height() < height * picture() * .9) return;
                    const double now = box.width() / picture() / before;
                    least = qMin(least, now);
                    most = qMax(most, now);
                };
                panel.toggle();
                if (!waitForSlide(qPrintable(what), [&] {
                    look();
                    if (window.windowState() == Qt::WindowFullScreen) root.setProperty("controlsIdle", true);
                    return !moving() && isOpen(panel) == open;
                }) || !settled(what + ", and stays")) return false;
                look();
                if (!output.isEmpty()) capture().save(output + "." + where + (open ? QString(" ") + panel.name : QString()) + ".png");
                if (least > .98 && most < 1.02 && std::abs(proportion() / before - 1) < .02) return true;
                qCritical().noquote() << "FAIL" << what << "from" << least << "to" << most << "of its proportion, at last" << proportion() / before;
                return false;
            };
            const auto opens = [&](const QString &name) {
                player.open(folder.filePath(name + ".mkv"));
                if (!until("a video with a line opens", [&] {
                    return player.loaded && player.title == name + ".mkv" && player.videoAspect > 0;
                })) return false;
                if (!player.paused) player.togglePause();
                return stopped("the line stays on screen") && settled(name + " shows its line");
            };
            const auto fullScreen = [&](bool full) {
                if ((window.windowState() == Qt::WindowFullScreen) != full) QMetaObject::invokeMethod(&root, "toggleFullscreen");
                window.resize(usual);
                root.setProperty("controlsIdle", full);
                return settled(full ? "full screen shows the line" : "the window shows the line");
            };
            // Wide has bars above and below, Narrow at the sides. Styled is as wide, with its own ASS style.
            int usualWidth[2]{};
            for (const char *name : {"Wide", "Standard", "Narrow", "Styled"}) {
                if (!opens(name)) return false;
                const bool wide = name == QString("Wide");
                for (const bool full : {false, true}) {
                    // The other shapes differ only in what the panels leave of the picture.
                    if (full && !wide && name != QString("Styled")) continue;
                    const QString where = QString(name) + (full ? " in full screen" : " in a window");
                    if (!fullScreen(full)) return false;
                    const auto alone = shownLine();
                    // Without a panel, mpv goes by the height of the window, whatever the shape of the video.
                    if (!usualWidth[full]) usualWidth[full] = alone.width();
                    if (number("sub-scale") != 1 || (name != QString("Styled") && std::abs(alone.width() - usualWidth[full]) > 1)) {
                        qCritical().noquote() << "FAIL the usual size" << where << number("sub-scale") << usualWidth[full] << alone.width();
                        return false;
                    }
                    for (const auto &panel : panels) {
                        if (!wide && &panel == &panels[2]) continue;
                        if (!slides(panel, true, where)) return false;
                        const auto open = shownLine();
                        const double left = picture();
                        if (!slides(panel, false, where)) return false;
                        qInfo().noquote() << "SIZE" << where << panel.name << "picture" << picture() << "->" << left << "text" << alone.width() << "->" << open.width();
                        if (std::abs(shownLine().width() - alone.width()) > 1) {
                            qCritical().noquote() << "FAIL the text has its old size after" << panel.name;
                            return false;
                        }
                    }
                }
                if (!fullScreen(false)) return false;
            }
            // Player's own style on an ASS line follows the rule too.
            prefs->setProperty("overrideASS", true);
            if (!settled("Player's style on an ASS line") || !slides(panels[0], true, "Forced style") || !slides(panels[0], false, "Forced style")) return false;
            prefs->setProperty("overrideASS", false);
            // The next file has another shape. Episodes stays open when the file was chosen there.
            if (!opens("Wide") || !slides(panels[1], true, "Wide")) return false;
            for (const char *next : {"Narrow", "Wide", "Standard"}) {
                item("leftPanel")->setProperty("chosen", folder.filePath(QString(next) + ".mkv"));
                if (!opens(next)) return false;
                if (!isOpen(panels[1])) { qCritical("FAIL Episodes stays open for a file chosen there"); return false; }
                if (!slides(panels[1], false, QString(next) + " chosen in Episodes") || !slides(panels[1], true, next)) return false;
            }
            // The other panels close for it.
            for (const char *next : {"Narrow", "Wide"}) {
                if (!opens(next == QString("Wide") ? "Narrow" : "Wide") || !slides(panels[0], true, "Before the next file") || !opens(next)) return false;
                if (isOpen(panels[0]) || number("sub-scale") != 1 || std::abs(shownLine().width() - usualWidth[0]) > 1) {
                    qCritical().noquote() << "FAIL the usual size in the next file" << next << number("sub-scale") << usualWidth[0] << shownLine().width();
                    return false;
                }
            }
            for (const auto &panel : {panels[0], panels[1]}) {
                const QString with = QString(" with ") + panel.name + " open";
                // Another size of the window. In a narrow one, the controls take two rows beside a panel and one without.
                for (const QSize size : {QSize(800, 760), QSize(1100, 620)}) {
                    if (!slides(panel, true, "Wide")) return false;
                    window.resize(size);
                    if (!settled("a resized window" + with) || !slides(panel, false, QString("%1 pixels wide").arg(size.width()))) return false;
                    window.resize(usual);
                    if (!settled("the usual window")) return false;
                }
                // Into full screen with the panel, and out again.
                for (const bool full : {true, false}) {
                    if (!slides(panel, true, full ? "Window" : "Full screen") || !fullScreen(full) ||
                        !slides(panel, false, full ? "Full screen after the window" : "Window after full screen")) return false;
                }
                // Another font size. It's the same with and without the panel.
                prefs->setProperty("subtitleSize", 52.);
                if (!settled("a larger font")) return false;
                const int larger = shownLine().width();
                prefs->setProperty("subtitleSize", 40.);
                if (!settled("the usual font")) return false;
                const int smaller = shownLine().width();
                if (!slides(panel, true, "Wide")) return false;
                prefs->setProperty("subtitleSize", 52.);
                if (!settled("a larger font" + with) || !slides(panel, false, "Larger font")) return false;
                if (larger < smaller * 1.2 || std::abs(shownLine().width() - larger) > 1) {
                    qCritical() << "FAIL a font size set with a panel open" << smaller << larger << shownLine().width();
                    return false;
                }
                prefs->setProperty("subtitleSize", 40.);
                if (!settled("the usual font again")) return false;
            }
            {
                // A screenshot has the same text with a panel as without one, and nothing on screen changes meanwhile.
                const auto files = [&] { return QDir(shots.path()).entryList({"*.png"}, QDir::Files, QDir::Time | QDir::Reversed); };
                QImage expected;
                bool steady = true;
                const auto shoot = [&](const QString &what, int count, const std::function<void()> &meanwhile = {}) {
                    const auto before = files();
                    const auto area = lowerHalf();
                    const auto still = capture().copy(area);
                    const auto box = line(still);
                    const double scale = number("sub-scale");
                    steady = true;
                    // mpv makes the file first and fills it afterwards. It's complete once Player says so.
                    int complete = 0;
                    QObject finished;
                    QObject::connect(&player, &Playback::indicatorRequested, &finished, [&](const QString &symbol) {
                        if (symbol == "camera") ++complete;
                    });
                    for (int i = 0; i < count; ++i) player.saveScreenshot(shots.path(), true);
                    if (meanwhile) meanwhile();
                    QElapsedTimer after;
                    if (!until(qPrintable(what), [&] {
                        if (!meanwhile) {
                            const auto now = capture().copy(area);
                            steady = steady && (player.paused ? now == still : line(now) == box);
                        }
                        if (complete < count || player.pictureHeld) return false;
                        if (!after.isValid()) after.start();
                        return after.elapsed() > 200;
                    })) return false;
                    if (!steady || (!meanwhile && number("sub-scale") != scale)) {
                        qCritical().noquote() << "FAIL the screen stays the same:" << what << steady << scale << number("sub-scale");
                        return false;
                    }
                    const auto now = files();
                    if (now.size() != before.size() + count) {
                        qCritical().noquote() << "FAIL a file for every screenshot:" << what << before.size() << now.size();
                        return false;
                    }
                    for (const auto &file : now) {
                        if (before.contains(file)) continue;
                        const QImage image(shots.filePath(file));
                        if (expected.isNull()) expected = image;
                        if (image.isNull() || image != expected) {
                            qCritical().noquote() << "FAIL the saved picture is the same:" << what << image.size() << line(image) << line(expected);
                            return false;
                        }
                    }
                    return true;
                };
                if (!shoot("a screenshot without a panel", 1)) return false;
                for (const auto &panel : panels) {
                    if (!slides(panel, true, "Screenshots") || !shoot(QString("a screenshot with ") + panel.name + " open", 1) ||
                        !shoot(QString("several screenshots with ") + panel.name + " open", 3)) return false;
                    // Closing it while mpv still saves.
                    if (!shoot(QString("a screenshot as ") + panel.name + " closes", 1, panel.toggle) ||
                        !until("mpv's own rule is back", [&] { return !moving() && !isOpen(panel) && number("sub-scale") == 1; }) ||
                        !settled("the line after the screenshot")) return false;
                }
                // mpv can't make a name out of this one. The size comes back all the same.
                if (!slides(panels[0], true, "Failing screenshot")) return false;
                const auto box = shownLine();
                const double scale = number("sub-scale");
                char *name = mpv_get_property_string(player.handle(), "screenshot-template");
                const QByteArray usualName(name);
                mpv_free(name);
                mpv_set_property_string(player.handle(), "screenshot-template", "%!");
                player.saveScreenshot(shots.path(), true);
                QElapsedTimer waited;
                waited.start();
                while (player.error.isEmpty() && waited.elapsed() < 5000) { processSmokeEvents(); frame(); QThread::msleep(5); }
                const bool failed = !player.error.isEmpty();
                player.dismissError();
                mpv_set_property_string(player.handle(), "screenshot-template", usualName.constData());
                if (!failed || !until("the text has its size after a failed screenshot", [&] {
                    return !player.pictureHeld && number("sub-scale") == scale && shownLine() == box;
                })) return false;
                // While the video plays, the line keeps its size on every picture.
                player.togglePause();
                if (!until("the video plays with the panel open", [&] { return !player.paused && player.position > .5; })) return false;
                expected = {};
                // Saving takes much longer than taking the picture, and the video goes on meanwhile.
                QObject watch;
                bool wasHeld = false, saved = false, freeFirst = false;
                QObject::connect(&player, &Playback::frameRequested, &watch, [&] {
                    if (player.pictureHeld) wasHeld = true;
                    else if (wasHeld && !saved) freeFirst = true;
                });
                QObject::connect(&player, &Playback::indicatorRequested, &watch, [&] { saved = true; });
                if (!shoot("a screenshot while the video plays", 1)) return false;
                if (!freeFirst) { qCritical() << "FAIL the video goes on while a screenshot is saved" << wasHeld << saved; return false; }
                player.togglePause();
                if (!stopped("the video pauses again")) return false;
                // Picture in picture closes the panel.
                QMetaObject::invokeMethod(shell, "toggleCompact");
                if (!until("picture in picture has mpv's own rule", [&] {
                    return root.property("compact").toBool() && !moving() && number("sub-scale") == 1;
                })) return false;
                QMetaObject::invokeMethod(shell, "toggleCompact");
                if (!until("the window is back", [&] { return !root.property("compact").toBool(); })) return false;
            }
