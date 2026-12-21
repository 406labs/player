        {
            // The wheel over the picture changes the volume in the same 5% steps as Up and Down.
            const int usual = player.volume();
            // Pause, so the short test video doesn't reach its end and change what later checks expect.
            if (!player.paused) player.togglePause();
            if (!until("paused for the wheel checks", [&] { return player.paused; })) return false;
            QPointingDevice wheelPad("Test volume trackpad", 43, QInputDevice::DeviceType::TouchPad,
                                     QPointingDevice::PointerType::Finger, QInputDevice::Capability::PixelScroll, 2, 0);
            const auto scrollAt = [&](QPointF point, QPoint angle, bool pad = false, Qt::ScrollPhase phase = Qt::NoScrollPhase,
                                      Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
                QWheelEvent event(point, window.mapToGlobal(point), pad ? angle / 2 : QPoint(), angle, Qt::NoButton,
                                  modifiers, phase, false, pad ? Qt::MouseEventSynthesizedBySystem : Qt::MouseEventNotSynthesized,
                                  pad ? &wheelPad : QPointingDevice::primaryPointingDevice());
                QCoreApplication::sendEvent(&window, &event);
            };
            const auto picture = [&] { return video->mapToScene({video->width() / 2, video->height() / 3}); };
            const auto scroll = [&](int y, bool pad = false) { scrollAt(picture(), {0, y}, pad); };
            const auto settle = [&] {
                // Lets the remainder of a gesture expire, as a pause between gestures does.
                QElapsedTimer pause;
                pause.start();
                while (pause.elapsed() < 400) { processSmokeEvents(); QThread::msleep(10); }
            };
            const auto volumeShows = [&](int expected) {
                return player.volume() == expected && card(expected ? "volume" : "muted",
                                                           expected ? QString("Volume %1%").arg(expected) : QString("Muted"), true);
            };

            player.setVolume(80);
            settle();
            scrollAt(picture(), {0, -240}, false, Qt::NoScrollPhase, Qt::AltModifier);
            if (!until("Alt+wheel changes speed by 1% per notch", [&] {
                return speedIs(.980) && player.volume() == 80 && card("speed", "Speed 0.980×");
            })) return false;
            scrollAt(picture(), {0, 120}, true, Qt::ScrollUpdate, fineSpeed);
            scrollAt(picture(), {0, 120}, true, Qt::ScrollMomentum, fineSpeed);
            if (!until("Alt+Shift+scroll changes speed by a thousandth and ignores inertia", [&] {
                return speedIs(.981) && player.volume() == 80;
            })) return false;
            scrollAt(picture(), {-120, 0}, false, Qt::NoScrollPhase, fineSpeed);
            if (!until("Shift-redirected wheel motion also adjusts fine speed", [&] { return speedIs(.980); })) return false;
            scroll(90);
            scrollAt(picture(), {0, 60}, false, Qt::NoScrollPhase, Qt::AltModifier);
            scrollAt(picture(), {0, 60}, false, Qt::NoScrollPhase, fineSpeed);
            scroll(60);
            if (!until("partial notches stay separate for volume, speed and fine speed", [&] {
                return speedIs(.980) && player.volume() == 80;
            })) return false;
            player.setSpeed(1);
            settle();
            for (int i = 0; i < 3; ++i) scroll(120);
            if (!until("three wheel notches up raise the volume to 95%", [&] { return volumeShows(95); })) return false;
            scroll(-120);
            if (!until("a notch down lowers it to 90%", [&] { return volumeShows(90); })) return false;

            player.setVolume(50);
            settle();
            for (int i = 0; i < 3; ++i) scroll(30, true);
            settle();
            if (player.volume() != 50) { qCritical() << "FAIL a touchpad brush shorter than a notch changed the volume" << player.volume(); return false; }
            for (int i = 0; i < 6; ++i) scroll(40, true);
            if (!until("a touchpad swipe two notches long raises the volume by two steps", [&] { return volumeShows(60); })) return false;

            settle();
            for (int i = 0; i < 4; ++i) scroll(30);
            if (!until("four fine wheel steps make one notch", [&] { return volumeShows(65); })) return false;
            settle();
            scroll(90);
            scroll(-90);
            settle();
            if (player.volume() != 65) { qCritical() << "FAIL reversing a scroll kept its remainder" << player.volume(); return false; }

            player.setVolume(0);
            settle();
            scroll(120);
            if (!until("a notch up from mute gives 5%", [&] { return volumeShows(5); })) return false;
            player.setVolume(100);
            settle();
            scroll(120);
            if (!until("a notch up at 100% keeps 100% and shows it", [&] { return volumeShows(100); })) return false;

            settle();
            scrollAt(picture(), {120, 20}, true);
            scrollAt(picture(), {120, 20}, true);
            settle();
            if (player.volume() != 100) { qCritical() << "FAIL a sideways swipe changed the volume" << player.volume(); return false; }

            // The control bar keeps the wheel, also where it floats over the picture.
            const auto overRail = [&] { return rail->mapToScene({rail->width() / 2, rail->height() - 6}); };
            scrollAt(overRail(), {0, -120});
            settle();
            if (player.volume() != 100) { qCritical() << "FAIL the wheel over the control bar changed the volume" << player.volume(); return false; }
            QMetaObject::invokeMethod(&root, "toggleFullscreen");
            if (!until("fullscreen hides the controls for the wheel", [&] {
                return root.property("fullscreen").toBool() && root.property("controlsIdle").toBool() && !rail->isVisible();
            })) return false;
            // Two quick parts of one notch arrive before the controls decide whether to show.
            scroll(-60);
            scroll(-60);
            settle();
            if (!until("the wheel over the picture in fullscreen leaves the controls hidden", [&] {
                return volumeShows(95) && root.property("controlsIdle").toBool() && !rail->isVisible();
            })) return false;
            // A whole touchpad gesture, with its start, its glide and its end, leaves the controls hidden.
            scrollAt(picture(), {0, 0}, true, Qt::ScrollBegin);
            scrollAt(picture(), {0, 120}, true, Qt::ScrollUpdate);
            scrollAt(picture(), {0, 120}, true, Qt::ScrollMomentum);
            scrollAt(picture(), {0, 0}, true, Qt::ScrollEnd);
            settle();
            if (!until("a touchpad gesture over the picture in fullscreen leaves the controls hidden", [&] {
                return volumeShows(100) && root.property("controlsIdle").toBool() && !rail->isVisible();
            })) return false;
            player.setVolume(95);
            settle();
            pointer(video, .5, QEvent::MouseMove);
            if (!until("moving the pointer shows the controls again", [&] {
                return !root.property("controlsIdle").toBool() && rail->isEnabled() && rail->opacity() > .99;
            })) return false;
            scrollAt(overRail(), {0, 120});
            settle();
            if (player.volume() != 95) { qCritical() << "FAIL the wheel over the floating control bar changed the volume" << player.volume(); return false; }
            QMetaObject::invokeMethod(&root, "toggleFullscreen");
            if (!until("fullscreen ends after the wheel checks", [&] { return !root.property("fullscreen").toBool(); })) return false;
            player.setVolume(100);
            settle();

            if (!QMetaObject::invokeMethod(&root, "openSettings")) return false;
            if (!until("Settings covers the player for the wheel", [&] { return root.property("modalOpen").toBool(); })) return false;
            // Over the dimmed picture, not over a Settings control that scrolls or changes its own value.
            scrollAt(QPointF(6, 6), {0, -120});
            settle();
            if (player.volume() != 100) { qCritical() << "FAIL the wheel changed the volume behind Settings" << player.volume(); return false; }
            click(item("closeSettings"), .5);
            if (!until("Settings closes before the episode list check", [&] { return !item("settingsWindow")->isVisible(); })) return false;

            // The episode list scrolls itself, and its search field doesn't stop the wheel over the picture.
            root.setProperty("showEpisodes", true);
            auto *list = item("episodeList");
            if (!until("episodes open for the wheel", [&] { return item("leftPanel")->opacity() == 1; })) return false;
            scrollAt(list->mapToScene(list->boundingRect().center()), {0, -120});
            scrollAt(list->mapToScene(list->boundingRect().center()), {0, -120});
            settle();
            if (player.volume() != 100) { qCritical() << "FAIL the wheel over the episode list changed the volume" << player.volume(); return false; }
            item("episodeSearch")->forceActiveFocus();
            scrollAt(video->mapToScene({video->width() - 20, video->height() / 3}), {0, -120});
            if (!until("the wheel over the picture works while the episode search has focus", [&] { return volumeShows(95); })) return false;
            root.setProperty("showEpisodes", false);
            if (!until("episodes close after the wheel checks", [&] { return !item("leftPanel")->isVisible(); })) return false;
            {
                // On a narrow window the episode list covers the picture, and a short list has nothing to scroll.
                const auto wide = window.size();
                window.resize(400, 420);
                player.setVolume(40);
                root.setProperty("showEpisodes", true);
                auto *panel = item("leftPanel");
                if (!until("episodes open over the picture on a narrow window", [&] {
                    return panel->opacity() == 1 && rail->x() < panel->width() &&
                        list->property("contentHeight").toReal() <= list->height();
                })) return false;
                settle();
                scrollAt(list->mapToScene(list->boundingRect().center()), {0, 120});
                scrollAt(panel->mapToScene({panel->width() / 2, 12}), {0, 120});
                settle();
                if (player.volume() != 40) { qCritical() << "FAIL the wheel over the episode panel changed the volume" << player.volume(); return false; }
                scrollAt(video->mapToScene({video->width() - 12, video->height() / 3}), {0, 120});
                if (!until("the wheel over the picture beside the episode panel still works", [&] { return player.volume() == 45; })) return false;
                root.setProperty("showEpisodes", false);
                window.resize(wide);
                if (!until("episodes close after the narrow window check", [&] { return !panel->isVisible() && window.size() == wide; })) return false;
                settle();
            }
            player.setVolume(usual);
            settle();
            player.togglePause();
            if (!until("playing after the wheel checks", [&] { return !player.paused; })) return false;
        }
