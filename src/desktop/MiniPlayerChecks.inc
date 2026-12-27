        {
            const auto full = window.geometry();
            const auto flags = window.flags();
            const auto pipWidth = QSettings().value("pip/width");
            const auto pipX = QSettings().value("pip/x");
            const auto mini = [&] {
                return root.property("miniPlayer").toBool() && window.flags().testFlag(Qt::WindowStaysOnTopHint)
                    && window.flags().testFlag(Qt::FramelessWindowHint) && !rail->isVisible()
                    && window.size() == QSize(360, 112) && item("miniPlay") && item("miniPlay")->isVisible()
                    && !item("audioVisualizer")->property("running").toBool() && !feedback->isVisible();
            };
            const auto restored = [&] {
                return !root.property("compact").toBool() && window.geometry() == full && window.flags() == flags
                    && window.minimumSize() == QSize(320, 200) && rail->isVisible();
            };
            const auto music = QFileInfo(originalFile).dir();
            player.openAt(music.filePath("Music/Tagged.mp3"), 3.);
            if (!until("mini player fixture has playback and cover art", [&] {
                return player.loaded && player.position > 3.1 && player.hasNext() &&
                    item("audioCover") && item("audioCover")->isVisible();
            })) {
                const auto *cover = item("audioCover");
                qCritical() << "mini player fixture loaded" << player.loaded << "title" << player.title << "paused" << player.paused
                            << "next" << player.hasNext() << "cover" << (cover && cover->isVisible())
                            << "History" << item("historyHome")->isVisible() << "policy" << player.audioPolicy();
                for (const char *name : {"filename", "idle-active", "core-idle", "eof-reached", "seeking", "time-pos"}) {
                    char *value = mpv_get_property_string(player.handle(), name);
                    qCritical() << "mpv" << name << (value ? value : "unavailable");
                    mpv_free(value);
                }
                return false;
            }
            click(item("play"), .5);
            // The exact position arrives a moment after the pause.
            const double reported = player.position;
            if (!stopped("pause the full audio view")) return false;
            const double position = player.position;
            qInfo("The paused position settled at %.5f after %.5f", position, reported);
            click(pip, .5);
            if (!until("mini player preserves paused position, cover, title and artist", [&] {
                return mini() && player.paused && std::abs(player.position - position) < .05 &&
                    item("audioCover")->isVisible() && item("audioTitle")->property("text") == "Daybreak" &&
                    item("audioArtist")->isVisible() && item("audioArtist")->property("text") == "Elia West" &&
                    item("miniPlay")->property("symbol") == "play";
            })) {
                const auto *cover = item("audioCover"), *title = item("audioTitle"), *artist = item("audioArtist");
                qCritical() << "mini player" << mini() << window.size() << "paused" << player.paused << "position" << player.position << "expected" << position
                            << "cover" << (cover && cover->isVisible()) << "title" << (title ? title->property("text") : QVariant())
                            << "artist" << (artist && artist->isVisible()) << (artist ? artist->property("text") : QVariant())
                            << "button" << (item("miniPlay") ? item("miniPlay")->property("symbol") : QVariant());
                return false;
            }
            if (!output.isEmpty()) capture().save(output + ".mini-player.png");
            {
                // The wheel works over the whole mini player, which shows the volume where the time was.
                const int before = player.volume() == 100 ? 95 : player.volume();
                player.setVolume(before);
                auto *time = item("miniTime");
                if (!until("the mini player shows its time before the wheel", [&] { return time && time->property("text").toString().startsWith(QStringLiteral("−")); }))
                    return false;
                const auto cover = item("audioCover")->mapToScene(item("audioCover")->boundingRect().center());
                QWheelEvent notch(cover, window.mapToGlobal(cover), {}, QPoint(0, 120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
                QCoreApplication::sendEvent(&window, &notch);
                if (!until("the wheel over the mini player raises the volume and shows it", [&] {
                    return player.volume() == before + 5 && time->property("text") == QString("%1%").arg(before + 5) && mini();
                })) return false;
                if (!until("the mini player shows its time again after the volume", [&] {
                    return time->property("text").toString().startsWith(QStringLiteral("−"));
                })) return false;
                {
                    // The volume shows while something still moves on a late animation clock.
                    SlideClock clock;
                    auto moving = delayAnimations(clock);
                    if (!moving) return false;
                    QElapsedTimer shown;
                    shown.start();
                    player.setVolume(before);
                    if (!until("the mini player shows the volume after a slow frame", [&] {
                        return time->property("text") == QString("%1%").arg(before);
                    }, &clock)) return false;
                    moving.reset();
                    // Moving the pointer restarts a QML timer, which brings the others up to date.
                    if (!until("the mini player shows its time after a slow frame", [&] {
                        mouse(cover, QEvent::MouseMove, Qt::NoButton);
                        return time->property("text").toString().startsWith(QStringLiteral("−"));
                    }, &clock)) return false;
                    if (shown.elapsed() < 1150) {
                        qCritical() << "FAIL a slow frame doesn't shorten a mini player notice" << shown.elapsed() << "ms";
                        return false;
                    }
                    qInfo("PASS a slow frame doesn't shorten a mini player notice");
                }
                // A press on the window, which starts a move, also gives it the keys.
                item("miniRestore")->forceActiveFocus();
                mouse(cover, QEvent::MouseButtonPress, Qt::LeftButton);
                mouse(cover, QEvent::MouseButtonRelease, Qt::NoButton);
                const bool paused = player.paused;
                if (item("miniRestore")->hasActiveFocus() || !keyPress(Qt::Key_Space) ||
                    !until("Space works in the mini player after a press", [&] { return player.paused != paused; })) {
                    qCritical("FAIL a press on the mini player gives it the keys");
                    return false;
                }
                if (!player.paused) player.togglePause();
                if (!until("the mini player is paused again", [&] { return player.paused && mini(); })) return false;
                if (!keyPress(Qt::Key_Up, fineSpeed) || !until("the mini player shows fine speed changes", [&] {
                    return speedIs(1.1) && time->property("text") == "1.100×" && mini();
                }) || !keyPress(Qt::Key_Backspace, Qt::AltModifier) || !speedIs(1)) return false;
            }
            {
                // The mini player is too small for the Custom bands, so they get a window of their own.
                auto *bands = item("equalizerWindow");
                if (!bands || !QMetaObject::invokeMethod(bands, "open")) return false;
                if (!until("the Custom equalizer opens in its own window and keeps the mini player", [&] {
                    return bands->isVisible() && bands->property("windowed").toBool() && !root.findChild<QObject *>("equalizerDialog")->property("visible").toBool() &&
                        mini() && !root.property("modalOpen").toBool();
                })) return false;
                QMetaObject::invokeMethod(bands, "close");
                if (!until("closing the equalizer window keeps the mini player", [&] { return !bands->isVisible() && mini(); })) return false;
            }
            const auto appearance = qualityPrefs->property("appearance");
            qualityPrefs->setProperty("appearance", QVariantMap{{"mode", 1}, {"selected", -1}});
            if (!until("mini player follows light mode and keeps the embedded cover", [&] {
                const auto image = capture();
                auto *cover = item("audioCover");
                const auto art = image.pixelColor(cover->mapToScene(cover->boundingRect().center()).toPoint());
                return image.pixelColor(6, 6) == Qt::white && item("audioTitle")->property("color").value<QColor>() == Qt::black &&
                    art.red() > 220 && art.blue() < 40 && player.paused;
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".mini-light.png");
            qualityPrefs->setProperty("appearance", appearance);
            const auto start = window.position();
            drag({50,50}, {-80,70});
            if (!wayland && !until("mini player drags by its artwork", [&] {
                return window.position() == start + QPoint(-80,70);
            })) return false;
            const auto moved = window.position();
            click(item("miniRestore"), .5);
            if (!until("returning from mini player keeps pause and video PiP preferences", [&] {
                return restored() && player.paused && std::abs(player.position - position) < .05 &&
                    QSettings().value("pip/width") == pipWidth && QSettings().value("pip/x") == pipX;
            })) return false;
            if (!space() || !until("resume audio in the full player", [&] {
                return !player.paused && player.position > position + .1;
            })) return false;
            auto *shortcut = root.findChild<QObject *>("toggleCompactShortcut");
            const double playing = player.position;
            if (!shortcut || !shortcut->property("enabled").toBool() ||
                !QMetaObject::invokeMethod(shortcut, "activated") ||
                !until("mini player shortcut keeps playing and restores its own position", [&] {
                    return mini() && !player.paused && player.position > playing && (wayland || moved == window.position());
                })) return false;
            {
                // L works in the mini player, which says what it did where the time was.
                auto &loop = player.abLoop;
                auto *time = item("miniTime");
                if (!loopKey() || !until("L in the mini player shows the loop start in place of the time", [&] {
                    return loop.pending() && time->property("text") == "Loop " + player.navigation.timestamp(loop.start()) && mini();
                })) return false;
                if (!until("the mini player plays on to the loop end", [&] { return player.position > loop.start() + 1.2; }) || !loopKey() ||
                    !until("a second L in the mini player says it is looping", [&] {
                    return loop.looping() && time->property("text") == "Looping" && mini();
                })) return false;
                double last = player.position;
                int returns = 0;
                if (!until("the mini player repeats the passage", [&] {
                    if (player.position < last - .8) ++returns;
                    last = player.position;
                    return returns >= 2 && mini();
                })) return false;
                if (!loopKey() || !until("a third L in the mini player says the loop is cleared", [&] {
                    return !loop.looping() && time->property("text") == "Loop cleared" && mini();
                })) return false;
            }
            click(item("miniPlay"), .5);
            if (!until("mini player pause updates the main controls", [&] {
                return mini() && player.paused && item("play")->property("symbol") == "play";
            })) return false;
            // DesktopMedia dispatches play/pause through the same model without registering media keys here.
            player.togglePause();
            if (!until("external playback change updates the mini player", [&] {
                return mini() && !player.paused && item("miniPlay")->property("symbol") == "pause";
            })) return false;
            click(item("miniNext"), .5);
            if (!until("next track uses the filename and record and disables next at folder end", [&] {
                return mini() && player.loaded && item("audioTitle")->property("text") == "Unplayed" &&
                    !item("audioArtist")->isVisible() && item("audioRecord")->isVisible() &&
                    !item("miniNext")->isEnabled() && item("miniPrevious")->isEnabled();
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".mini-untagged.png");
            click(item("miniPrevious"), .5);
            if (!until("previous track restores tagged details without leaving mini player", [&] {
                return mini() && player.loaded && item("audioCover")->isVisible() &&
                    item("audioTitle")->property("text") == "Daybreak" && item("audioArtist")->isVisible();
            })) return false;
            const double beforeRestore = player.position;
            click(item("miniRestore"), .5);
            if (!until("restoring while playing resumes visualization without interrupting audio", [&] {
                return restored() && !player.paused && player.position > beforeRestore &&
                    item("audioVisualizer")->property("running").toBool();
            })) return false;
            window.resize(320, 200);
            // The utility row lays out its overflow button on the next frame.
            if (!until("narrow audio controls move into More", [&] {
                return item("more")->isVisible() && !pip->isVisible() && rail->width() == window.width();
            })) return false;
            click(item("more"), .5);
            if (!until("More offers the mini player in a narrow window", [&] {
                return tools->property("opened").toBool() && item("compactAction")->isVisible() &&
                    item("compactAction")->property("text") == "Mini player";
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".mini-menu.png");
            click(item("compactAction"), .5);
            if (!until("More opens the floating audio controls", [&] {
                return mini() && !tools->property("visible").toBool();
            })) return false;
            player.setAudioPolicy("ask");
            player.open(music.filePath("Music/Prelude.m4a"));
            if (!until("opening another audio track keeps the mini player", [&] {
                return mini() && player.loaded && player.position > .1 && player.title == "Prelude.m4a";
            }) || !finish() || !until("track completion prompt fits inside the mini player", [&] {
                return mini() && prompt->property("opened").toBool() && player.nextFile == "Tagged.mp3" &&
                    prompt->property("height").toReal() <= window.height();
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".mini-prompt.png");
            keyPress(Qt::Key_Return);
            if (!until("mini player advances from the prompt", [&] {
                return mini() && player.loaded && player.title == "Tagged.mp3" && !prompt->property("visible").toBool();
            })) return false;
            click(item("miniPrevious"), .5);
            if (!until("reaching a video restores the prior window and regular PiP action", [&] {
                return player.loaded && player.hasVideo && window.size() == QSize(320, 200) && window.flags() == flags &&
                    !root.property("compact").toBool() && item("compactAction")->property("text") == "Picture in picture" &&
                    orientedVideo();
            })) return false;
            window.setGeometry(full);
        }
