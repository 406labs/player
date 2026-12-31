        {
            // The interface loads while the window opens, as long as the start screen has loaded every module it needs.
            const auto modules = [](const QString &name) {
                static const QRegularExpression line("^import ([A-Z][\\w.]*)", QRegularExpression::MultilineOption);
                QFile file(":/" + name);
                QSet<QString> found;
                if (!file.open(QIODevice::ReadOnly)) return found;
                const auto text = QString::fromUtf8(file.readAll());
                for (auto each = line.globalMatch(text); each.hasNext();) found << each.next().captured(1);
                return found;
            };
            QSet<QString> missing;
            for (const auto &name : QDir(":/").entryList({"*.qml"}, QDir::Files)) missing += modules(name);
            if (!missing.contains("QtQuick.Controls.Basic")) { qCritical("FAIL the interface's files can't be read"); return false; }
            missing -= modules("StartScreen.qml");
            if (!missing.isEmpty()) { qCritical() << "FAIL the start screen doesn't load" << missing; return false; }
            qInfo("PASS nothing holds up the interface while the window opens");
            // The start screen over the real History, whose folders answer when they are told to.
            auto *engine = qmlEngine(&root);
            auto *style = engine->rootContext()->contextProperty("ui").value<QObject *>();
            auto *home = item("historyHome");
            // Two slow drives. They keep the threads that read folders waiting, or everyone who asks about a drive.
            static std::atomic_bool silent, mute, unplugged;
            silent = mute = unplugged = false;
            QTemporaryDir drives;
            const auto drive = QFileInfo(drives.path()).canonicalFilePath();
            const Volume disk{drive, "Series", "smoke:start"}, other{QFileInfo(originalFile).path(), "Episodes", "smoke:other"};
            // Without its drive, a folder's place belongs to the drive beneath.
            const auto beneath = [](const Volume &volume) { return Volume{QFileInfo(volume.root).path(), "Main", "smoke:main"}; };
            history.setVolumes([disk, other, beneath] {
                while (mute || (silent && QThreadPool::globalInstance()->contains(QThread::currentThread()))) QThread::msleep(2);
                return unplugged ? QList<Volume>{beneath(disk), beneath(other)} : QList<Volume>{disk, other};
            });
            const auto volumes = qScopeGuard([&] { silent = mute = unplugged = false; history.setVolumes(); });
            player.showHistory();
            const auto episode = [&](const QString &show) { return QString("%1/%2/%2 S01E01.mkv").arg(drive, show); };
            // A file without a drive is on a quick one.
            const auto put = [&](const QString &file, const Volume &volume) {
                history.opened(file, 12, 0, {}, false, {}, {}, volume);
                history.updateProgress(file, 5, 12);
            };
            put(originalFile, other);
            for (const QString show : {"Lantern Quay", "Harbor Lights", "Slack Water"}) {
                const auto file = episode(show);
                if (!QDir().mkpath(QFileInfo(file).path()) || !QFile::copy(originalFile, file)) return false;
                put(file, disk);
            }
            history.refresh();
            auto *preferences = engine->rootContext()->contextProperty("prefs").value<QObject *>();
            const auto savedAppearance = preferences->property("appearance");
            QPointer<QQuickItem> screen, logo;
            QElapsedTimer shown;
            const auto begin = [&](bool waiting, bool reduced = false) {
                silent = waiting;
                history.refresh();
                QQmlComponent component(engine, QUrl("qrc:/StartScreen.qml"));
                screen = qobject_cast<QQuickItem *>(component.create());
                if (!screen) { qCritical().noquote() << "FAIL" << component.errorString(); return false; }
                screen->setProperty("reducedMotion", reduced);
                screen->setParentItem(home);
                QObject::connect(screen, SIGNAL(finished()), screen, SLOT(deleteLater()));
                logo = screen->findChild<QQuickItem *>("startLogo");
                screen->setProperty("home", QVariant::fromValue(home));
                shown.start();
                return logo != nullptr;
            };
            auto *brand = home->property("logo").value<QQuickItem *>();
            const auto place = [](QQuickItem *thing) { return thing->mapRectToScene(thing->boundingRect()); };
            const auto together = [](const QRectF &a, const QRectF &b) {
                return qAbs(a.x() - b.x()) < 1 && qAbs(a.y() - b.y()) < 1 && qAbs(a.width() - b.width()) < 1 && qAbs(a.height() - b.height()) < 1;
            };
            const auto differing = [](const QImage &a, const QImage &b, const QRect &except = {}) {
                int count = 0;
                for (int y = 0; y < a.height(); ++y) for (int x = 0; x < a.width(); ++x) if (!except.contains(x, y)) {
                    const QColor one = a.pixelColor(x, y), two = b.pixelColor(x, y);
                    if (qAbs(one.red() - two.red()) + qAbs(one.green() - two.green()) + qAbs(one.blue() - two.blue()) > 24) ++count;
                }
                return count;
            };
            const auto save = [&](const QImage &image, const QString &name) { if (!output.isEmpty()) image.save(output + ".start-" + name + ".png"); };

            for (const bool dark : {false, true}) for (const QSize size : {QSize(1120, 740), QSize(560, 380), QSize(320, 200)}) {
                auto appearance = savedAppearance.toMap();
                appearance["mode"] = dark ? 2 : 1;
                appearance["selected"] = dark ? -1 : 1;
                preferences->setProperty("appearance", appearance);
                window.resize(size);
                silent = false;
                if (!scansDone("the cards are ready before the start is tried")) return false;
                // The stills and the glyphs can come a little later. The text cursor blinks.
                item("historySearch")->setProperty("focus", false);
                QImage settled;
                if (!until("History stands still", [&] {
                    const auto now = capture();
                    const bool same = !settled.isNull() && settled.size() == now.size() && differing(settled, now) == 0;
                    settled = now;
                    return same;
                })) return false;
                const auto name = QString("%1-%2").arg(dark ? "dark" : "light").arg(size.width());
                if (!begin(true)) return false;
                const auto background = style->property("background").value<QColor>(), accent = style->property("accent").value<QColor>();
                const QImage empty = [&] { QImage image(size, settled.format()); image.fill(background); return image; }();
                QImage first;
                QRectF middle, line;
                // Nothing of History shows through, and the logo and its line are complete.
                if (!until("the logo stands over its line in the middle of an empty window", [&] {
                    first = capture();
                    middle = place(logo);
                    line = place(screen->findChild<QQuickItem *>("startLine"));
                    const auto mark = first.pixelColor(middle.center().toPoint()), edge = first.pixelColor((middle.topLeft() + QPointF(4, middle.height() / 2)).toPoint());
                    const auto runner = first.pixelColor(place(screen->findChild<QQuickItem *>("startRunner")).center().toPoint());
                    return !differing(first, empty, middle.united(line).toAlignedRect().adjusted(-1, -1, 1, 1)) && mark == background && edge == accent && runner == accent;
                }, nullptr, 300)) { save(first, name + "-failed"); return false; }
                save(first, name + "-logo");
                if (qAbs(middle.center().x() - size.width() / 2.) > 1 || qAbs(middle.center().y() - size.height() / 2.) > 1 || middle.width() < brand->width() * 2) {
                    qCritical() << "FAIL the logo is large and in the middle" << middle; return false;
                }
                if (!QRectF({}, size).contains(line) || line.top() <= middle.bottom()) { qCritical() << "FAIL the line is under the logo" << line << middle; return false; }
                const auto row = [&] { return capture().copy(line.toAlignedRect()); };
                const auto before = row();
                if (!until("the line moves", [&] { return differing(before, row()) > 20; }, nullptr, 500)) return false;
                save(capture(), name + "-line");
                silent = false;
                int steps = 0;
                bool twice = false, forward = true, half = false;
                qreal from = place(logo).x();
                QRectF last;
                {
                    SlideClock clock;
                    if (!until("the logo goes to its place and History appears", [&] {
                        if (!screen) return true;
                        const auto now = place(logo);
                        if (now.x() < from) ++steps;
                        forward &= now.x() <= from;
                        // The place in the header stays empty until the logo is there. A display that is scaled can put
                        // its edges between two pixels.
                        const auto header = place(brand).adjusted(-3, -3, 3, 3);
                        if (now.x() > header.right() && now.y() > header.bottom()) {
                            density = 1.5;
                            const auto spot = capture().copy(QRectF(header.topLeft() * density, header.size() * density).toRect());
                            density = 1;
                            QImage nothing(spot.size(), spot.format());
                            nothing.fill(background);
                            twice |= differing(spot, nothing) > 0;
                        }
                        from = now.x();
                        last = now;
                        if (!half && now.x() < middle.x() / 2) { half = true; save(capture(), name + "-half"); }
                        return false;
                    }, &clock)) return false;
                }
                // The last picture before the swap is a step short of the end at most.
                if (steps < 5 || !forward || twice || qAbs(last.x() - place(brand).x()) > 8 || qAbs(last.width() - brand->width()) > 2) {
                    qCritical() << "FAIL the logo takes one way, to where History has it" << steps << forward << twice << last << place(brand); return false;
                }
                if (!until("History is as it always is", [&] {
                    return home->property("rise") == 0 && !home->property("arriving").toBool() && !differing(settled, capture());
                })) { save(capture(), name + "-failed"); return false; }
            }
            window.resize(1120, 740);

            // What's in front of History is also in front of the start screen: it looks the same without that behind it.
            const auto over = [&](QQuickItem *thing) {
                const auto inside = place(thing).toAlignedRect().adjusted(8, 8, -8, -8);
                const auto with = capture().copy(inside);
                screen->setVisible(false);
                const auto without = capture().copy(inside);
                screen->setVisible(true);
                return thing->isVisible() && !inside.isEmpty() && !differing(with, without);
            };
            const auto button = [&]() -> QQuickItem * {
                auto pending = home->childItems();
                while (!pending.isEmpty()) {
                    auto *next = pending.takeFirst();
                    if (next->objectName() == "continueWatching" && next->isVisible() && next->isEnabled() && root.boundingRect().contains(place(next))) return next;
                    pending.append(next->childItems());
                }
                return nullptr;
            };
            if (!until("a card offers to continue", [&] { return button(); })) return false;
            const auto point = place(button()).center();
            const auto clickThere = [&] { mouse(point, QEvent::MouseButtonPress, Qt::LeftButton); mouse(point, QEvent::MouseButtonRelease, Qt::NoButton); };

            // While all of them take their time, the start screen stays. A click there was for something that nobody could
            // see, and letters are for the search.
            auto *search = item("historySearch");
            QTimer accepted;
            accepted.setInterval(60000);
            QObject::connect(search, SIGNAL(accepted()), &accepted, SLOT(start()));
            QMetaObject::invokeMethod(home, "takeFocus");
            if (!begin(true) || !until("the start screen shows", [&] { return shown.elapsed() > 100; })) return false;
            clickThere();
            for (const QChar letter : QString("lantern")) {
                QKeyEvent press(QEvent::KeyPress, letter.toUpper().unicode(), Qt::NoModifier, letter);
                QCoreApplication::sendEvent(&window, &press);
            }
            for (const auto key : {Qt::Key_Return, Qt::Key_Enter, Qt::Key_Tab, Qt::Key_Backtab}) keyPress(key);
            if (search->property("text") != "lantern" || !search->hasActiveFocus() || accepted.isActive()) {
                qCritical() << "FAIL keys go to the search and open nothing yet" << search->property("text") << search->hasActiveFocus() << accepted.isActive(); return false;
            }
            keyPress(Qt::Key_Escape);
            if (!search->property("text").toString().isEmpty() || !search->hasActiveFocus()) { qCritical("FAIL Escape empties the search and stays there"); return false; }
            player.fail("Something else went wrong");
            const bool told = over(item("errorBanner"));
            player.dismissError();
            if (!told) { qCritical("FAIL a problem shows over the start screen"); return false; }
            if (!until("the start screen stays for as long as a drive takes", [&] { return shown.elapsed() > 2500; })) return false;
            const auto line = place(screen->findChild<QQuickItem *>("startLine")).toAlignedRect();
            const auto then = capture().copy(line);
            if (!until("and its line still moves", [&] { return differing(then, capture().copy(line)) > 20; }, nullptr, 500)) return false;
            if (!screen || !history.reading() || !home->property("arriving").toBool() || screen->property("patience") != 30000) {
                qCritical("FAIL only drives that don't answer end the start screen without a card"); return false;
            }
            screen->setProperty("patience", 100);
            if (!until("drives that don't answer get cards that say so", [&] { return !screen; }, nullptr, 2000)) return false;
            if (history.reading() != 4 || home->property("arriving").toBool()) { qCritical("FAIL History shows although everything still loads"); return false; }
            silent = false;
            if (!scansDone("the click opens nothing") || !player.path().isEmpty()) { qCritical("FAIL a click through the start screen does nothing"); return false; }
            keyPress(Qt::Key_Return);
            if (!accepted.isActive()) { qCritical("FAIL Return works again in the search"); return false; }
            clickThere();
            if (!until("the same click continues a video once History shows", [&] { return !player.path().isEmpty() && player.loaded; })) return false;
            player.showHistory();
            if (!until("History is back", [&] { return home->isVisible(); }) || !scansDone("its cards are ready")) return false;

            // A slow drive doesn't hold up the cards of the others. Those all come together.
            for (const QString show : {"Harbor Lights", "Slack Water"}) put(episode(show), {});
            if (!begin(true)) return false;
            int left = 0;
            if (!until("the logo leaves for the cards that are ready", [&] {
                if (screen && !left && logo->property("way").toReal() > 0) left = history.reading();
                return !screen;
            }, nullptr, 2000)) return false;
            save(capture(), "one-slow");
            const auto cards = history.groups();
            const auto loading = std::count_if(cards.cbegin(), cards.cend(), [](const QVariant &card) { return card.toMap()["loading"].toBool(); });
            if (left != 2 || history.reading() != 2 || cards.size() != 4 || loading != 2 || !button()) {
                qCritical() << "FAIL only the cards on slow drives still load" << left << history.reading() << cards.size() << loading << button(); return false;
            }
            silent = false;
            if (!until("their cards follow", [&] { return !history.reading(); })) return false;
            for (const QString show : {"Harbor Lights", "Slack Water"}) put(episode(show), disk);
            history.refresh();
            if (!scansDone("everything is on slow drives again") || !history.usable()) { qCritical("FAIL a card can be used"); return false; }
            // A card without its drive answers at once, but there's nothing to play yet.
            unplugged = true;
            history.refresh();
            if (!until("cards without their drives don't count as ready", [&] { return !history.reading() && !history.usable(); })) return false;
            unplugged = false;
            history.refresh();
            if (!scansDone("the drives are back")) return false;

            // A file from another drive opens while the cards still wait for theirs.
            if (!begin(true) || !until("the start screen shows", [&] { return shown.elapsed() > 100; })) return false;
            {
                QMimeData load;
                load.setUrls({QUrl::fromLocalFile(originalFile)});
                QT_WARNING_PUSH
                QT_WARNING_DISABLE_DEPRECATED // Its replacement needs a newer Qt than Linux distributions ship.
                QDragEnterEvent enter(QPoint(300, 200), Qt::CopyAction, &load, Qt::LeftButton, Qt::NoModifier);
                QT_WARNING_POP
                QCoreApplication::sendEvent(&window, &enter);
                if (!until("a dragged file gets its frame over the start screen", [&] {
                    return capture().pixelColor(7, window.height() / 2) == root.property("accent").value<QColor>();
                }, nullptr, 1000)) return false;
                QDropEvent drop(QPointF(300, 200), Qt::CopyAction, &load, Qt::LeftButton, Qt::NoModifier);
                QCoreApplication::sendEvent(&window, &drop);
            }
            if (!until("a dropped file plays without the drive that is silent", [&] { return !home->isVisible() && player.position > .1 && orientedVideo(); })) return false;
            if (screen || home->property("arriving").toBool() || !silent) { qCritical("FAIL the start screen makes way for a dropped file"); return false; }
            silent = false;
            player.showHistory();
            if (!until("History is back", [&] { return home->isVisible(); }) || !scansDone("its cards are ready")) return false;

            // If the file's own drive is silent, the note about that shows too.
            mute = true;
            if (!begin(true)) return false;
            player.open(originalFile);
            if (!until("a file that takes long to open says so over the start screen", [&] { return screen && item("historyOpening")->isVisible() && over(item("historyOpening")); }, nullptr, 3000)) return false;
            silent = mute = false;
            if (!until("and then plays", [&] { return !home->isVisible() && !screen && player.position > .1 && orientedVideo(); })) return false;
            player.showHistory();
            if (!until("History is back", [&] { return home->isVisible(); }) || !scansDone("its cards are ready")) return false;

            // Without motion there is no line and no way, only the end of it.
            if (!begin(true, true) || !until("the start screen shows", [&] { return shown.elapsed() > 100; })) return false;
            const auto still = place(logo);
            bool between = screen->findChild<QQuickItem *>("startLine")->isVisible();
            silent = false;
            if (!until("reduced motion shows History without a way", [&] {
                if (screen) between |= !together(place(logo), still) && !together(place(logo), place(brand));
                return !screen;
            })) return false;
            if (between) { qCritical("FAIL nothing moves with reduced motion"); return false; }

            // A video that opens meanwhile is there at once.
            if (!begin(true) || !until("the start screen shows", [&] { return shown.elapsed() > 100; })) return false;
            player.open(originalFile);
            silent = false;
            if (!until("a video that opens ends the start screen", [&] { return !home->isVisible(); }) ||
                !until("the video plays", [&] { return player.position > .1 && orientedVideo(); })) return false;
            if (screen || home->property("arriving").toBool()) { qCritical("FAIL the start screen makes way for a video"); return false; }

            // The Play/Pause key continues the last video during the start screen too. This stands in for the system.
            struct System final : DesktopMediaBackend {
                DesktopMediaState &state;
                explicit System(DesktopMediaState &state) : state(state) {}
                void bringForward(QWindow &) override {}
                void publish(const DesktopMediaState &published, bool) override { state = published; }
            };
            DesktopMediaState state;
            DesktopMedia media(player, window, [&](DesktopMedia &, QWindow &) { return std::make_unique<System>(state); });
            preferences->setProperty("keyContinues", true);
            const auto last = [&](const QString &show, const Volume &volume) {
                player.showHistory();
                put(episode(show), volume);
                history.refresh();
                return scansDone("its folder is read") && until("the key has a video to continue", [&] { return home->isVisible() && state.resumable && state.path == episode(show); });
            };
            // How far the logo gets before the video shows.
            const auto way = [&] { return logo ? logo->property("way").toReal() : 0; };
            const auto pressed = [&] {
                if (!begin(true) || !until("the start screen shows", [&] { return shown.elapsed() > 100; })) return false;
                media.command(MediaCommand::Toggle);
                return true;
            };
            if (!last("Lantern Quay", disk) || !pressed()) return false;
            if (!until("the key waits for the video's folder, behind the logo", [&] { return shown.elapsed() > 700; }) ||
                !screen || way() > 0 || !player.path().isEmpty()) { qCritical("FAIL the logo stays while the key waits"); return false; }
            silent = false;
            qreal farthest = 0;
            if (!until("the key's video follows the logo", [&] { farthest = qMax(farthest, way()); return !home->isVisible(); }) ||
                !until("it plays", [&] { return player.loaded && !player.paused && player.position > 5; })) return false;
            if (screen || farthest > 0) { qCritical() << "FAIL History doesn't show in between" << farthest; return false; }

            if (!last("Slack Water", {}) || !pressed()) return false;
            if (!until("the key doesn't wait for another drive, and the start screen makes way for its video", [&] { return player.loaded && !player.paused && !screen; }) || !silent) return false;
            silent = false;

            // History can show while the key still waits, because another card is ready or because nothing answers.
            for (const bool ready : {true, false}) {
                player.showHistory();
                put(episode("Slack Water"), ready ? Volume{} : disk);
                if (!last("Lantern Quay", disk) || !pressed()) return false;
                if (!ready) screen->setProperty("patience", 100);
                if (!until("History shows while the key waits", [&] { return !screen; }, nullptr, 5000)) return false;
                if (!until("the key goes on waiting", [&] { return shown.elapsed() > 1500; })) return false;
                if (history.usable() != ready || !history.loading(QFileInfo(episode("Lantern Quay")).path()) || !home->isVisible() || !player.path().isEmpty()) {
                    qCritical("FAIL nothing opens before the drive has answered"); return false;
                }
                silent = false;
                if (!until("the key's video follows once its drive has answered", [&] { return player.path() == episode("Lantern Quay") && player.loaded && !player.paused; })) return false;
            }
            preferences->setProperty("keyContinues", false);
            preferences->setProperty("appearance", savedAppearance);
        }
