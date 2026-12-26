        {
            // The pointer hides when it rests over the picture, and comes back with the first move.
            const auto blank = [&] {
                const auto *cursor = QGuiApplication::overrideCursor();
                return cursor && cursor->shape() == Qt::BlankCursor;
            };
            const auto hidden = [&] { return root.property("pointerHidden").toBool() && blank(); };
            const auto wait = [&](int ms) {
                QElapsedTimer pause;
                pause.start();
                while (pause.elapsed() < ms) { processSmokeEvents(); QThread::msleep(10); }
            };
            if (root.property("fullscreen").toBool()) QMetaObject::invokeMethod(&root, "toggleFullscreen");
            if (!until("windowed for the pointer checks", [&] { return !root.property("fullscreen").toBool(); })) return false;
            // Paused, so the short video doesn't reach its end. A paused picture hides the pointer too.
            if (!player.paused) player.togglePause();
            if (!until("paused for the pointer checks", [&] { return player.paused; })) return false;
            const auto center = video->mapToScene(video->boundingRect().center());
            mouse(center, QEvent::MouseMove, Qt::NoButton);
            if (hidden()) { qCritical("FAIL the pointer hides as soon as it moves over the picture"); return false; }
            if (!until("a pointer resting over the picture in a window hides", hidden)) return false;
            mouse(center + QPointF(4, 0), QEvent::MouseMove, Qt::NoButton);
            // The cursor comes back before the scene handles the move.
            if (blank() || root.property("pointerHidden").toBool()) {
                qCritical("FAIL moving the pointer shows it at once");
                return false;
            }
            qInfo("PASS moving the pointer shows it at once");
            if (!rail->isVisible() || rail->opacity() < .99) { qCritical("FAIL the window's controls stay while the pointer hides"); return false; }
            qInfo("PASS the window's controls stay while the pointer hides");

            // Over the controls the pointer stays.
            pointer(rail, .5, QEvent::MouseMove);
            wait(3600);
            if (blank() || root.property("pointerHidden").toBool()) { qCritical("FAIL the pointer hides over the controls"); return false; }
            qInfo("PASS the pointer stays over the controls");

            // A menu over the picture keeps it too.
            mouse(center, QEvent::MouseMove, Qt::NoButton);
            if (!until("the pointer hides again over the picture", hidden)) return false;
            for (auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
                QMouseEvent event(type, center, center, window.mapToGlobal(center), Qt::RightButton,
                                  type == QEvent::MouseButtonPress ? Qt::RightButton : Qt::NoButton, Qt::NoModifier);
                QCoreApplication::sendEvent(&window, &event);
            }
            auto *menu = root.findChild<QObject *>("playbackMenu");
            if (!until("the right-click menu opens over the picture", [&] { return menu && menu->property("visible").toBool(); }))
                return false;
            wait(3600);
            if (blank()) { qCritical("FAIL the pointer hides while the menu is open"); return false; }
            qInfo("PASS the pointer stays while the menu is open");
            QMetaObject::invokeMethod(menu, "close");
            if (!until("the menu closes", [&] { return !menu->property("visible").toBool(); })) return false;

            // In full screen it hides with the controls, even though nothing moves.
            QMetaObject::invokeMethod(&root, "toggleFullscreen");
            if (!until("full screen for the pointer checks", [&] { return root.property("fullscreen").toBool(); })) return false;
            mouse(center, QEvent::MouseMove, Qt::NoButton);
            if (!until("a still pointer in full screen hides with the controls", [&] {
                return hidden() && root.property("controlsIdle").toBool() && !rail->isVisible();
            })) return false;
            mouse(center + QPointF(4, 0), QEvent::MouseMove, Qt::NoButton);
            if (blank()) { qCritical("FAIL moving the pointer in full screen shows it at once"); return false; }
            if (!until("moving the pointer in full screen brings the controls and the pointer back", [&] {
                return !blank() && !root.property("controlsIdle").toBool() && rail->isVisible();
            })) return false;
            QMetaObject::invokeMethod(&root, "toggleFullscreen");
            if (!until("full screen ends after the pointer checks", [&] { return !root.property("fullscreen").toBool(); })) return false;
            // Leaving the window shows the pointer for the next app.
            mouse(center, QEvent::MouseMove, Qt::NoButton);
            if (!until("the pointer hides before it leaves", hidden)) return false;
            QEvent leave(QEvent::Leave);
            QCoreApplication::sendEvent(&window, &leave);
            if (blank()) { qCritical("FAIL leaving the window shows the pointer"); return false; }
            qInfo("PASS leaving the window shows the pointer");
        }
