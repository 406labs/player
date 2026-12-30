        {
            // History's own screen before its first entry, and after its last.
            auto *context = qmlContext(&root)->engine()->rootContext();
            auto *style = context->contextProperty("ui").value<QObject *>();
            const auto savedAppearance = qualityPrefs->property("appearance");
            const auto savedSize = window.size();
            const auto look = [&](int mode, int selected) {
                auto appearance = savedAppearance.toMap();
                appearance["mode"] = mode;
                appearance["selected"] = selected;
                qualityPrefs->setProperty("appearance", appearance);
            };
            const auto screen = [&] { return item("emptyHistory"); };
            const auto showing = [&](const char *name) { auto *child = item(name); return child && child->isVisible(); };
            const auto text = [&](const char *name) { auto *child = item(name); return child ? child->property("text").toString() : QString(); };
            const auto inside = [&](const char *name) {
                auto *child = item(name);
                return child && screen()->mapRectToScene(screen()->boundingRect()).adjusted(-.5, -.5, .5, .5)
                    .contains(child->mapRectToScene(child->boundingRect()));
            };
            const auto below = [&](const char *lower, const char *upper) {
                auto *low = item(lower), *high = item(upper);
                return low->mapToScene({0, 0}).y() >= high->mapToScene({0, high->height()}).y();
            };
            const auto save = [&](const QString &name) {
                if (output.isEmpty()) return;
                // The mark and the plus paint a frame after they load.
                frame();
                processSmokeEvents();
                capture().save(output + ".empty-" + name + ".png");
            };

            // The screen stands in for the cards, and the last removal brings it back.
            if (!until("an empty History offers one place to open a file, with the keyboard on it", [&] {
                return screen() && showing("emptyHistoryOpen") && item("emptyHistoryOpen")->hasActiveFocus()
                    && !showing("historyOpen") && !showing("historyList") && !showing("historySearch");
            })) return false;
            history.opened(originalFile, 12, 0, {}, false, {}, {}, {});
            if (!until("the first entry replaces the empty screen and returns the keys to search", [&] {
                return !screen() && showing("historyList") && showing("historyOpen") && item("historySearch")->hasActiveFocus();
            })) return false;
            item("historySearch")->setProperty("text", "nothing matches this");
            if (!until("a search without results keeps the cards' own message", [&] {
                return !screen() && item("historyHome")->property("matches").toInt() == 0 && showing("historyList");
            })) return false;
            item("historySearch")->setProperty("text", "");
            window.resize(320, 200);
            history.removeFile(originalFile);
            if (!until("removing the last entry brings the empty screen back above Undo", [&] {
                return screen() && showing("historyUndo") && item("emptyHistoryOpen")->hasActiveFocus()
                    && below("historyUndo", "emptyHistoryOpen") && inside("emptyHistoryOpen");
            })) return false;
            save("undo-smallest");
            click(item("historyUndo"), .5);
            if (!until("Undo replaces the empty screen with the card", [&] { return !screen() && showing("historyList"); })) return false;
            history.clear();
            window.resize(1120, 740);
            if (!until("clearing History brings the empty screen back", [&] { return screen() && !showing("historyUndo"); })) return false;

            // Mouse, keyboard, shortcut and drop all reach the same place.
            int asked = 0;
            const auto savedChooser = player.mediaChooser;
            player.mediaChooser = [&] { ++asked; return QString(); };
            click(item("emptyHistoryOpen"), .5);
            keyPress(Qt::Key_Space);
            keyPress(Qt::Key_Return);
            if (asked != 3) { qCritical("FAIL a click, Space and Return each open the file dialog: %d", asked); return false; }
            auto *shortcut = root.findChild<QObject *>("openFile");
            if (!shortcut || !shortcut->property("enabled").toBool() || !QMetaObject::invokeMethod(shortcut, "activated") || asked != 4) {
                qCritical("FAIL the Open file shortcut works without the toolbar's button");
                return false;
            }
            player.mediaChooser = savedChooser;

            QAccessible::setActive(true);
            const auto announced = [&](const char *name, QAccessible::Role role, const QString &label) {
                auto *face = QAccessible::queryAccessibleInterface(item(name));
                return face && face->role() == role && face->text(QAccessible::Name) == label;
            };
            if (!until("a screen reader gets the heading, the explanation and the button, and no decoration", [&] {
                auto *picture = QAccessible::queryAccessibleInterface(item("emptyHistoryPicture"));
                return announced("emptyHistoryTitle", QAccessible::Heading, "Drop in a video or audio file")
                    && announced("emptyHistoryDetail", QAccessible::StaticText, text("emptyHistoryDetail"))
                    && announced("emptyHistoryOpen", QAccessible::Button, "Open file")
                    && (!picture || !picture->childCount());
            })) return false;

            // The tile sinks only for something Player can open.
            QTemporaryDir folder;
            const auto touch = [&](const char *name) {
                QFile file(folder.filePath(name));
                return file.open(QIODevice::WriteOnly) && file.write("x") == 1;
            };
            if (!touch("notes.pdf") || !touch("words.srt") || !touch("other.mkv")) return false;
            const auto url = [&](const char *name) { return QUrl::fromLocalFile(folder.filePath(name)); };
            const auto media = QUrl::fromLocalFile(originalFile);
            QMimeData load;
            const auto enter = [&](const QList<QUrl> &urls) {
                load.clear();
                load.setUrls(urls);
                QT_WARNING_PUSH
                QT_WARNING_DISABLE_DEPRECATED // Its replacement needs a newer Qt than Linux distributions ship.
                QDragEnterEvent event(QPoint(300, 200), Qt::CopyAction, &load, Qt::LeftButton, Qt::NoModifier);
                QT_WARNING_POP
                QCoreApplication::sendEvent(&window, &event);
            };
            const auto leave = [&] { QDragLeaveEvent event; QCoreApplication::sendEvent(&window, &event); };
            const auto drop = [&] {
                QDropEvent event(QPointF(300, 200), Qt::CopyAction, &load, Qt::LeftButton, Qt::NoModifier);
                QCoreApplication::sendEvent(&window, &event);
            };
            const auto sink = [&] { return screen()->property("sink").toDouble(); };
            const auto resting = [&] { return screen() && sink() == 0 && text("emptyHistoryTitle") == "Drop in a video or audio file"; };
            screen()->setProperty("reducedMotion", false);
            double least = 1;
            enter({media});
            if (!waitForSlide("dragging a video sinks the tile step by step", [&] {
                if (sink() > 0) least = std::min(least, sink());
                return least < 1 && sink() == 1 && text("emptyHistoryTitle") == "Let go to play it";
            })) return false;
            save("dragging");
            double most = 0;
            leave();
            if (!waitForSlide("a cancelled drag brings the tile back step by step", [&] {
                if (sink() < 1) most = std::max(most, sink());
                return most > 0 && resting();
            })) return false;
            screen()->setProperty("reducedMotion", true);
            enter({media});
            if (sink() != 1 || text("emptyHistoryTitle") != "Let go to play it") { qCritical("FAIL reduced motion sinks the tile at once"); return false; }
            leave();
            if (!resting()) { qCritical("FAIL reduced motion returns the tile at once"); return false; }
            screen()->setProperty("reducedMotion", false);
            const QList<QPair<const char *, QList<QUrl>>> ignored{
                {"a subtitle file", {url("words.srt")}}, {"a folder", {QUrl::fromLocalFile(folder.path())}},
                {"several files", {media, url("other.mkv")}}, {"an unsupported file", {url("notes.pdf")}},
                {"a missing file", {url("gone.mkv")}}, {"a web address", {QUrl("https://example.org/a.mkv")}}};
            for (const auto &[name, urls] : ignored) {
                enter(urls);
                if (!resting()) { qCritical("FAIL %s promises to play", name); return false; }
                leave();
            }
            // Letting go keeps doing what it did: an explanation, or nothing for several files.
            for (const auto &[name, urls] : ignored) {
                if (urls.first().scheme() == "https") continue;
                enter(urls);
                drop();
                const bool complains = urls.size() == 1;
                QElapsedTimer wait;
                wait.start();
                while (complains && player.error.isEmpty() && wait.elapsed() < 5000) {
                    processSmokeEvents();
                    QThread::msleep(5);
                }
                if (player.error.isEmpty() == complains || player.loaded) { qCritical("FAIL dropping %s", name); return false; }
                player.dismissError();
            }
            if (!until("files Player can't open leave the empty screen as it was", resting)) return false;

            // Room for everything, down to the smallest window, with and without the offer.
            const auto real = context->contextProperty("defaultOffer");
            struct Offer final : QQmlPropertyMap { Offer() : QQmlPropertyMap(this, nullptr) {} } offer;
            QJSEngine *engine = context->engine();
            QJSValue log = engine->newArray();
            engine->globalObject().setProperty("smokeOffer", log);
            for (const auto *name : {"prepare", "shown", "hidden", "dismiss", "makeDefault"})
                offer.insert(name, QVariant::fromValue(engine->evaluate(QString("(value) => { smokeOffer.push('%1' + (value === undefined ? '' : ' ' + value)) }").arg(name))));
            const auto calls = [&] { return engine->evaluate("smokeOffer.splice(0).join(',')").toString(); };
            for (const auto *name : {"offered", "video", "audio", "canChange"}) offer.insert(name, true);
            context->setContextProperty("defaultOffer", &offer);
            if (!until("the offer counts as seen after a moment on screen", [&] {
                return showing("emptyHistoryOffer") && engine->evaluate("smokeOffer.includes('shown')").toBool();
            })) return false;
            for (const auto &size : {QSize(1120, 740), QSize(700, 420), QSize(560, 480), QSize(320, 480), QSize(320, 200)}) for (bool offered : {true, false}) {
                offer.insert("offered", offered);
                window.resize(size);
                const auto name = QString("%1x%2%3").arg(size.width()).arg(size.height()).arg(offered ? "-offer" : "");
                if (!until(qPrintable("the empty screen fits " + name), [&] {
                    if (showing("emptyHistoryOffer") != offered || !inside("emptyHistoryTitle") || !inside("emptyHistoryDetail") || !inside("emptyHistoryOpen")) return false;
                    if (item("emptyHistoryTile")->height() < 24 || !below("emptyHistoryTitle", "emptyHistoryTile")) return false;
                    return !offered || (inside("emptyHistoryQuestion") && inside("emptyHistoryAccept") && inside("emptyHistoryLater") && inside("emptyHistoryNever")
                        && below("emptyHistoryOffer", "emptyHistoryDetail") && below("emptyHistoryOffer", "emptyHistoryOpen"));
                })) return false;
                save(name);
            }
            offer.insert("offered", true);
            window.resize(1120, 740);
            if (!until("the offer asks about video and audio", [&] {
                return text("emptyHistoryQuestion") == "Make Player your default for video and audio?"
                    && announced("emptyHistoryAccept", QAccessible::Button, "Make default")
                    && QAccessible::queryAccessibleInterface(item("emptyHistoryAccept"))->text(QAccessible::Description) == text("emptyHistoryQuestion");
            })) return false;
            calls();
            for (const auto &[name, answer] : {std::pair{"emptyHistoryAccept", "makeDefault"}, {"emptyHistoryLater", "dismiss false"}, {"emptyHistoryNever", "dismiss true"}}) {
                click(item(name), .5);
                const auto got = calls();
                if (got != answer || !item("emptyHistoryOpen")->hasActiveFocus()) { qCritical("FAIL %s: %s", name, qPrintable(got)); return false; }
            }
            offer.insert("audio", false);
            if (!until("the offer names only video when audio is set", [&] { return text("emptyHistoryQuestion") == "Make Player your default for video?"; })) return false;
            offer.insert("audio", true);
            offer.insert("video", false);
            if (!until("the offer names only audio when video is set", [&] { return text("emptyHistoryQuestion") == "Make Player your default for audio?"; })) return false;
            offer.insert("video", true);

            // Every theme: a tile that stands out, and never a red one with a white triangle.
            const auto themes = style->property("themes").toList().size();
            const auto luminance = [](const QColor &color) {
                const auto linear = [](double x) { return x <= .04045 ? x / 12.92 : std::pow((x + .055) / 1.055, 2.4); };
                return .2126 * linear(color.redF()) + .7152 * linear(color.greenF()) + .0722 * linear(color.blueF());
            };
            const auto contrast = [&](const QColor &a, const QColor &b) {
                const auto x = luminance(a), y = luminance(b);
                return (std::max(x, y) + .05) / (std::min(x, y) + .05);
            };
            const auto tileIs = [&](bool neutral) {
                const auto tile = screen()->property("tileColor").value<QColor>(), mark = screen()->property("tileInk").value<QColor>();
                const auto background = style->property("background").value<QColor>();
                return screen()->property("neutralTile").toBool() == neutral && contrast(tile, background) >= 3 && contrast(tile, mark) >= 3
                    && tile == style->property(neutral ? "text" : "accent").value<QColor>();
            };
            for (int theme = 0; theme < themes; ++theme) for (int mode : {2, 1}) {
                look(mode, theme - 1);
                const auto name = QString("%1-%2").arg(style->property("themes").toList().at(theme).toMap()["name"].toString().toLower(), mode == 2 ? "dark" : "light");
                const auto accent = style->property("accent").value<QColor>();
                const bool neutral = name.startsWith("youtube") || contrast(accent, style->property("background").value<QColor>()) < 3;
                if (!until(qPrintable("the tile stands out in " + name), [&] {
                    // The tile's top edge, away from the mark.
                    auto *tile = item("emptyHistoryTile");
                    const auto pixel = capture().pixelColor(tile->mapToScene({tile->width() / 2, tile->height() * .3}).toPoint());
                    return tileIs(neutral) && pixel.rgb() == screen()->property("tileColor").value<QColor>().rgb();
                })) return false;
                save(name);
            }
            auto custom = savedAppearance.toMap();
            for (const auto &[accent, neutral] : {std::pair{"#c2183a", true}, {"#ff5a4d", true}, {"#e08a00", false}, {"#2060d0", false}, {"#f4f4f4", true}}) {
                custom["mode"] = 1;
                custom["selected"] = 3;
                custom["custom"] = QVariantList{QVariantMap{{"name", "Mine"}, {"light", "#ffffff"}, {"lightAccent", accent}, {"dark", "#000000"}, {"darkAccent", accent}}};
                qualityPrefs->setProperty("appearance", custom);
                const bool plain = neutral || contrast(QColor(accent), Qt::white) < 3;
                if (!until(qPrintable(QString("a custom %1 theme picks its tile by color").arg(accent)), [&] { return tileIs(plain); })) return false;
            }
            qualityPrefs->setProperty("appearance", savedAppearance);
            QAccessible::setActive(false);

            // Nothing moves, so nothing should ask for another frame.
            if (!until("the empty screen settles", resting)) return false;
            {
                int wanted = 0;
                const auto render = QObject::connect(&control, &QQuickRenderControl::renderRequested, &window, [&] { ++wanted; });
                const auto change = QObject::connect(&control, &QQuickRenderControl::sceneChanged, &window, [&] { ++wanted; });
                QElapsedTimer idle;
                idle.start();
                while (idle.elapsed() < 1200) { processSmokeEvents(); QThread::msleep(5); }
                QObject::disconnect(render);
                QObject::disconnect(change);
                if (wanted) { qCritical("FAIL the idle empty screen asked for %d frames", wanted); return false; }
                qInfo("PASS the idle empty screen asks for no frames");
            }

            // Dropping a file opens it, and playback unloads the screen and its offer.
            calls();
            enter({media});
            drop();
            if (!until("dropping a video plays it and unloads the empty screen", [&] {
                return player.loaded && player.position > .1 && !screen() && video->hasActiveFocus();
            })) return false;
            if (!calls().contains("hidden")) { qCritical("FAIL playback leaves the offer open"); return false; }
            player.showHistory();
            if (!until("the first file's card takes the empty screen's place", [&] {
                return item("historyHome")->isVisible() && !screen() && showing("historyList") && history.groups().size() == 1;
            })) return false;
            if (calls().contains("prepare")) { qCritical("FAIL a full History loads the empty screen for a moment"); return false; }
            context->setContextProperty("defaultOffer", real);
            engine->globalObject().deleteProperty("smokeOffer");
            window.resize(savedSize);
            history.clear();
            if (!until("the empty screen is ready for the next check", resting)) return false;
        }
