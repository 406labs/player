        {
            click(item("episodesButton"), .5);
            if (!until("current episode selected", [&] {
                return item("leftPanel")->opacity() == 1 && item("episodeList")->property("currentIndex") == 1;
            })) return false;
            item("episodeSearch")->setProperty("text", "10 épiso");
            if (!until("episode search keeps source index", [&] {
                return item("episodeList")->property("count") == 1 && item("episodeList")->property("currentIndex") == 0;
            })) return false;
            click(item("currentEpisode"), .5);
            if (!until("jump to current clears episode search", [&] {
                return item("episodeList")->property("count") == 2 && item("episodeList")->property("currentIndex") == 1;
            })) return false;
            click(item("episodesHistory"), .5);
            if (!until("History never offers to change the desktop in a headless run", [&] {
                auto *offer = item("defaultPlayerOffer"), *menu = item("appMenuOffer");
                return item("historyHome")->isVisible() && offer && !offer->isVisible() && menu && !menu->isVisible();
            })) return false;
            if (!until("history groups both plays by folder", [&] {
                const auto groups = history.groups();
                return item("historyHome")->isVisible() && !item("leftPanel")->isVisible() && groups.size() == 1 &&
                    groups.first().toMap()["history"].toList().size() == 2 &&
                    groups.first().toMap()["available"].toBool();
            })) return false;
            auto *style = qmlContext(&root)->contextProperty("ui").value<QObject *>();
            const auto savedAppearance = qualityPrefs->property("appearance");
            const auto savedSize = window.size();
            emit history.revealFailed();
            auto *unavailable = root.findChild<QObject *>("folderUnavailable");
            if (!unavailable || !style) return false;
            for (int mode : {2, 1}) {
                qualityPrefs->setProperty("appearance", QVariantMap{{"mode", mode}, {"selected", 3}});
                if (mode == 1) window.resize(320, 200);
                if (!until(mode == 2 ? "folder alert uses the dark panel and accent" : "folder alert fits the smallest light window", [&] {
                    auto *ok = item("folderUnavailableAccept");
                    if (!unavailable->property("opened").toBool() || !ok || !ok->hasActiveFocus()) return false;
                    auto *panel = unavailable->property("background").value<QQuickItem *>();
                    if (!panel || !root.boundingRect().contains(panel->mapRectToScene(panel->boundingRect()))) return false;
                    const auto button = ok->mapToScene({10, ok->height() / 2}).toPoint();
                    const auto pixels = capture();
                    return pixels.pixelColor(panel->mapToScene({12, 12}).toPoint()).rgb() == style->property("panel").value<QColor>().rgb()
                        && pixels.pixelColor(button).rgb() == style->property("accent").value<QColor>().rgb();
                })) return false;
                if (!output.isEmpty()) capture().save(output + (mode == 2 ? ".folder-dark.png" : ".folder-light.png"));
            }
            click(item("folderUnavailableAccept"), .5);
            if (!until("reveal error closes", [&] { return !unavailable->property("visible").toBool(); })) return false;
            window.resize(savedSize);
            frame();
            click(item("clearHistory"), .5);
            if (!until("clear history defaults to Cancel", [&] {
                auto *cancel = item("clearHistoryDialogCancel");
                return cancel && cancel->hasActiveFocus();
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".clear-history.png");
            keyPress(Qt::Key_Return);
            if (!until("Return cancels without clearing history", [&] {
                return !item("historyHome")->property("modalOpen").toBool() && history.groups().size() == 1;
            })) return false;
            qualityPrefs->setProperty("appearance", savedAppearance);
            {
                // The series details close with their X.
                auto *home = item("historyHome");
                QMetaObject::invokeMethod(home, "showDetails", Q_ARG(QVariant, history.groups().value(0).toMap()["path"]));
                auto *details = root.findChild<QObject *>("historyDetails");
                if (!until("the series details open", [&] { return details && details->property("opened").toBool(); })) return false;
                click(item("closeHistoryDetails"), .5);
                if (!until("the X closes the series details", [&] {
                    return !details->property("visible").toBool() && !home->property("modalOpen").toBool();
                })) return false;
            }
            auto *historyList = item("historyList");
            auto *searchHistory = item("historySearch");
            auto *entries = item("historyCards");
            if (!searchHistory || !entries) return false;
            const auto firstCard = [&] {
                QQuickItem *card = nullptr;
                QMetaObject::invokeMethod(entries, "itemAt", Q_RETURN_ARG(QQuickItem *, card), Q_ARG(int, 0));
                return card;
            };
            searchHistory->setProperty("text", "not-present");
            if (!until("empty history search", [&] { return entries->property("count") == 0; })) return false;
            searchHistory->setProperty("text", "2 épiso");
            if (!until("history search keeps latest episode as continue target", [&] {
                return entries->property("count") == 1 && history.groups().first().toMap()["name"] == "Episode 10.mkv";
            })) return false;
            searchHistory->setProperty("text", "");
            const auto latest = history.groups().first().toMap();
            const auto dir = latest["folder"].toString();
            const auto path = latest["path"].toString();
            history.updateProgress(path, 4, 12, 3, "Middle");
            const auto savedHistory = [] { return QSettings().value("history/recent").toByteArray(); };
            const auto beforeCard = savedHistory();
            auto *undo = item("historyUndo");
            if (!until("the folder card offers removal", [&] {
                return undo && !undo->isVisible() && firstCard() && firstCard()->findChild<QQuickItem *>("historyRemoveCard");
            })) return false;
            click(firstCard()->findChild<QQuickItem *>("historyRemoveCard"), .5);
            window.resize(320, 200);
            if (!until("Undo stays visible after removing the last card in a small window", [&] {
                return History().groups().isEmpty() && undo->isVisible() && history.removedName() == QDir(dir).dirName()
                    && root.boundingRect().contains(undo->mapRectToScene(undo->boundingRect()));
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".history-undo.png");
            click(undo, .5);
            if (!until("Undo restores both saved rows in order with their dates, progress and bookmarks", [&] {
                return !undo->isVisible() && savedHistory() == beforeCard && entries->property("count") == 1;
            })) return false;
            window.resize(savedSize);
            history.removeFile(path);
            history.expand(dir, false, true);
            if (!until("See Files includes media outside history in natural order", [&] {
                const auto group = history.groups().first().toMap();
                const auto files = group["files"].toList();
                return !group["loading"].toBool() && files.size() == 2 && group["next"] == path &&
                    !files.last().toMap()["recent"].toBool() && files.first().toMap()["percent"].toInt() > 0;
            })) return false;
            if (!until("local history still renders upright", [&] {
                auto *entry = firstCard();
                auto *image = entry ? entry->findChild<QQuickItem *>("historyStill") : nullptr;
                if (!image || !image->isVisible()) return false;
                const QImage pixels = capture();
                const auto top = pixels.pixelColor(image->mapToScene({image->width()/2, image->height()/4}).toPoint());
                const auto bottom = pixels.pixelColor(image->mapToScene({image->width()/2, image->height()*.75}).toPoint());
                return top.red() > top.blue() + 80 && bottom.blue() > bottom.red() + 80;
            })) return false;
            window.resize(1120, 740);
            if (!until("history opens with title and search above centered cards", [&] {
                auto *card = firstCard();
                return card && card->width() == 960 && card->x() == 80 &&
                    historyList->property("contentY").toReal() == 0 &&
                    searchHistory->mapToScene({}).y() > historyList->y() + 50;
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".history.png");
            auto entry = history.groups().first().toMap()["files"].toList().first().toMap();
            if (!QMetaObject::invokeMethod(item("historyHome"), "showOptions", Q_ARG(QVariant, QVariant(entry)))) return false;
            auto *remove = item("historyRemoveFile"), *cancel = item("historyCancel"), *reveal = item("historyReveal");
            if (!until("file actions stay aligned with removal separated from Cancel", [&] {
                return remove && cancel && reveal && remove->isVisible() && reveal->isVisible() &&
                    remove->y()==cancel->y() && cancel->y()==reveal->y() &&
                    cancel->x() >= remove->x()+remove->width()+16 && reveal->x() >= cancel->x()+cancel->width()+8 &&
                    root.findChild<QObject *>("historyOptions")->property("opened").toBool();
            })) return false;
            const auto outlined = [&] {
                for (auto *button : {remove, cancel, reveal}) {
                    auto *box = button->property("background").value<QQuickItem *>();
                    auto *border = box ? box->property("border").value<QObject *>() : nullptr;
                    if (!border || border->property("color") != style->property("track")) return false;
                }
                return true;
            };
            if (!until("file actions beside each other all have the outline", outlined)) return false;
            if (!output.isEmpty()) capture().save(output + ".options.png");
            window.resize(320, 480);
            if (!until("file actions below each other all have the outline", [&] {
                return remove->y() < cancel->y() && cancel->y() < reveal->y() && outlined();
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".options-narrow.png");
            click(cancel,.5);
            if (!until("Cancel closes file actions without removing history", [&] {
                return !item("historyHome")->property("modalOpen").toBool() && history.groups().size()==1;
            })) return false;
            window.resize(1120, 740);
            const auto beforeFile = savedHistory();
            if (!QMetaObject::invokeMethod(item("historyHome"), "showOptions", Q_ARG(QVariant, QVariant(entry)))) return false;
            if (!until("file actions reopen", [&] {
                return root.findChild<QObject *>("historyOptions")->property("opened").toBool();
            })) return false;
            click(remove, .5);
            if (!until("removing a file offers Undo by filename", [&] {
                return History().groups().isEmpty() && undo->isVisible() && history.removedName() == entry["name"].toString()
                    && !item("historyHome")->property("modalOpen").toBool();
            })) return false;
            click(undo, .5);
            if (!until("Undo restores only the last file removal", [&] {
                return !undo->isVisible() && savedHistory() == beforeFile && firstCard();
            })) return false;
            window.resize(800, 400);
            frame();
            const auto sceneY = [](QQuickItem *i) { return i->mapToScene({}).y(); };
            auto *card = firstCard();
            auto *open = item("historyOpen");
            const auto toolbarY = sceneY(open), searchY = sceneY(searchHistory), cardY = sceneY(card);
            historyList->setProperty("contentY", historyList->property("contentY").toReal() + 80);
            if (!until("history search and cards scroll together under the fixed toolbar", [&] {
                return sceneY(open) == toolbarY && sceneY(searchHistory) == searchY - 80 && sceneY(card) == cardY - 80;
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".scrolled.png");
            const QPointF point(400, 365);
            QWheelEvent scroll(point, window.mapToGlobal(point), {}, QPoint(0, -120), Qt::NoButton,
                               Qt::NoModifier, Qt::NoScrollPhase, false);
            QCoreApplication::sendEvent(&window, &scroll);
            if (!until("wheel over expanded files scrolls the whole page", [&] {
                return sceneY(open) == toolbarY && sceneY(searchHistory) < searchY - 90
                    && sceneY(searchHistory) - searchY == sceneY(card) - cardY;
            })) return false;
            window.resize(800, 546);
            const auto first = history.groups().first().toMap()["path"].toString();
            history.removeFolder(dir, false);
            if (!until("history removal keeps files and progress", [&] {
                return History().groups().isEmpty() && QFileInfo::exists(path) && PlaybackStore().load(first).percent() > 0;
            })) return false;

            // Simulate startup with several local folders. Hold the GUI event
            // loop until all three scan completions are ready to deliver.
            const auto mediaDir = QFileInfo(originalFile).dir();
            for (const auto &file : {originalFile, mediaDir.filePath("Season 2/Episode 1.mkv"),
                                     mediaDir.filePath("Music/Scene.mkv")}) {
                history.opened(file, 12, 0, {}, false, {}, {}, {});
                history.updateProgress(file, 3, 12);
            }
            history.refresh();
            int updates = 0;
            QObject observer;
            QObject::connect(&history, &History::changed, &observer, [&] { ++updates; });
            if (!QThreadPool::globalInstance()->waitForDone(5000)) {
                qCritical("FAIL waiting for History folder scans");
                return false;
            }
            if (!until("completed History scans restore all three files and their progress", [&] {
                if (!updates || entries->property("count") != 3) return false;
                for (const auto &entry : history.groups()) {
                    const auto group = entry.toMap();
                    if (!group["available"].toBool() || group["percent"].toInt() != 25) return false;
                }
                return true;
            })) return false;
            if (updates != 1) {
                qCritical() << "FAIL expected one History update, got" << updates;
                return false;
            }
            if (!until("refreshed History allows resume and shows a thumbnail", [&] {
                auto *row = firstCard();
                if (!row) return false;
                auto *resume = row->findChild<QQuickItem *>("continueWatching");
                auto *still = row->findChild<QQuickItem *>("historyStill");
                return resume && resume->isEnabled() && still && still->isVisible();
            })) return false;
            // Keep a check pending across the switch from History to playback without going online.
            auto *context = qmlContext(&root)->engine()->rootContext();
            auto *updater = context->contextProperty("updater").value<QObject *>();
            SmokeUpdater pending(updater);
            pending.insert("phase", "checking");
            pending.insert("checking", true);
            searchHistory->forceActiveFocus();
            const auto searchPosition = searchHistory->mapToScene({0, 0});
            context->setContextProperty("updater", &pending);
            auto *label = item("historyUpdateCheckLabel");
            if (!until("update check leaves History search in place with keyboard focus", [&] {
                return label && label->isVisible() && label->property("text") == "Checking for updates…"
                    && searchHistory->hasActiveFocus() && searchHistory->mapToScene({0, 0}) == searchPosition;
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".checking.png");
            window.resize(320, 200);
            if (!until("update check fits beside Settings in the smallest window", [&] {
                return label->property("text") == "Checking…" && !label->property("truncated").toBool()
                    && label->mapToScene({label->width(), 0}).x() < item("historySettings")->mapToScene({0, 0}).x();
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".checking-compact.png");
            window.resize(savedSize);
            // A refresh can also run while a previously announced offer is still actionable.
            pending.insert("takeAnnouncement", QVariant::fromValue(context->engine()->evaluate("() => false")));
            pending.insert("available", "9.1.0");
            pending.insert("phase", "available");
            auto *review = item("historyUpdate");
            if (!until("an hourly check keeps the Review card usable", [&] {
                return label->isVisible() && review && review->isVisible() && review->isEnabled()
                    && searchHistory->hasActiveFocus();
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".checking-offer.png");
            // A launch that can claim the announcement plays it, then settles on the card.
            // The headless window is never active, so let History announce as if it were.
            auto *home = item("historyHome");
            home->setProperty("canAnnounce", true);
            pending.insert("takeAnnouncement", QVariant::fromValue(context->engine()->evaluate("() => true")));
            pending.insert("available", "9.2.0");
            auto *announcement = item("updateAnnouncement");
            if (!until("an available update is announced in the toolbar", [&] {
                return announcement && announcement->isVisible() && !review->isEnabled();
            })) return false;
            if (!until("the announcement settles on the Review card", [&] {
                return !announcement->isVisible() && review->isEnabled() && label->isVisible();
            })) return false;
            home->setProperty("canAnnounce", false);
            player.open(originalFile);
            if (!until("update check follows playback into the title without taking the keys", [&] {
                return player.loaded && !player.paused && player.position > .1 && video->hasActiveFocus()
                    && !label->isVisible() && window.title() == player.title + " · Checking for updates…";
            })) return false;
            const auto position = player.position;
            context->setContextProperty("updater", updater);
            if (!until("playback advances and the title returns to the filename after checking", [&] {
                return player.position > position && window.title() == player.title && video->hasActiveFocus();
            })) return false;
            player.showHistory();
            if (!until("History clears the update check", [&] {
                return item("historyHome")->isVisible() && !label->isVisible();
            })) return false;
            history.clear();

            // A series on an external drive: unplugged, plugged back in elsewhere, then moved.
            QTemporaryDir drives;
            const auto drive = drives.path() + "/Series-4TB", again = drives.path() + "/Series-4TB 1";
            const auto season = drive + "/Show/Season 3";
            const auto episode = season + "/Show S03E07.mkv";
            if (!QDir().mkpath(season) || !QFile::copy(originalFile, episode)) return false;
            const auto mountedAt = [](const QString &root) {
                return [root] { return root.isEmpty() ? QList<Volume>{} : QList<Volume>{{root, "Series-4TB", "smoke:series"}}; };
            };
            history.setVolumes(mountedAt(drive));
            history.opened(episode, 12, 0, {}, false, {}, {}, mountedAt(drive)().first());
            history.updateProgress(episode, 6, 12);
            history.refresh();
            const auto onlyCard = [&] { return history.groups().size() == 1 ? history.groups().first().toMap() : QVariantMap{}; };
            const auto cardChild = [&](const char *name) {
                auto *card = firstCard();
                return card ? card->findChild<QQuickItem *>(name) : nullptr;
            };
            if (!until("a card on an external drive keeps a still", [&] {
                auto *still = cardChild("historyStill");
                return onlyCard()["available"].toBool() && still && still->isVisible()
                    && !QDir(HistoryStills::folder()).entryList(QDir::Files).isEmpty();
            })) return false;
            if (!until("the drive is unplugged", [&] { return QDir().rename(drive, drives.path() + "/unplugged"); })) return false;
            history.setVolumes(mountedAt({}));
            // History notices the drive leaving while it's on screen.
            if (!until("an unplugged drive's card asks for it by name and keeps its progress and still", [&] {
                const auto group = onlyCard();
                auto *place = cardChild("historyPlaceText"), *locate = cardChild("locateFolder");
                auto *resume = cardChild("continueWatching"), *still = cardChild("historyStill");
                return group["place"] == "disconnected" && group["percent"].toInt() == 50
                    && place && place->isVisible() && place->property("text") == "Connect “Series-4TB” to continue with S3E07"
                    && locate && locate->isVisible() && !locate->property("primary").toBool()
                    && resume && !resume->isVisible() && still && still->isVisible();
            })) return false;
            const auto locateLook = [&] {
                auto *locate = cardChild("locateFolder");
                auto *box = locate ? locate->property("background").value<QQuickItem *>() : nullptr;
                return box ? QVariantList{locate->size(), locate->property("foreground"), box->property("color"),
                                          QQmlProperty::read(box, "border.color")} : QVariantList{};
            };
            const auto unpluggedLook = locateLook();
            if (!output.isEmpty()) capture().save(output + ".history-unplugged.png");
            {
                std::unique_ptr<QQuickImageResponse> response;
                std::atomic<QThread *> finisher{nullptr};
                {
                    HistoryStills stills; // Waits for its decoder on destruction.
                    response.reset(stills.requestImageResponse(onlyCard()["still"].toString().section('/', 3), {}));
                    QObject::connect(response.get(), &QQuickImageResponse::finished, response.get(),
                                     [&] { finisher = QThread::currentThread(); }, Qt::DirectConnection);
                }
                // Qt deletes the response on this signal, so no other thread may still be emitting it.
                if (!until("a still finishes on its response's own thread", [&] { return finisher == response->thread(); })) return false;
                std::unique_ptr<QQuickTextureFactory> texture(response->textureFactory());
                if (!texture || texture->image().width() <= 1) {
                    qCritical("FAIL A card loses its still while its drive is unplugged");
                    return false;
                }
            }
            // The drive returns at another mount point. History notices without a refresh.
            if (!until("the drive is plugged in again", [&] { return QDir().rename(drives.path() + "/unplugged", again); })) return false;
            history.setVolumes(mountedAt(again));
            const auto moved = again + "/Show/Season 3/Show S03E07.mkv";
            // On Windows the thumbnail decoder can hold the episode open during the rename below.
            if (!until("a returning drive restores playback and its thumbnail", [&] {
                const auto group = onlyCard();
                auto *resume = cardChild("continueWatching");
                auto *still = cardChild("historyStill");
                return group["available"].toBool() && group["place"] == "" && group["path"] == moved
                    && group["percent"].toInt() == 50 && resume && resume->isVisible() && resume->isEnabled()
                    && still && still->isVisible() && still->property("source").toUrl() == group["still"].toUrl();
            })) return false;
            {
                // A large poster from the TVmaze cache, so nothing goes online.
                auto *service = qmlContext(&root)->contextProperty("tvmaze").value<TVmaze *>();
                const auto seed = [&](const QString &url) {
                    const auto name = QCryptographicHash::hash(url.toUtf8(), QCryptographicHash::Sha256).toHex();
                    return service->cacheDirectory() + "/" + QString::fromLatin1(name) + ".body";
                };
                const QString poster = "https://static.tvmaze.com/poster.jpg";
                if (!service || !QDir().mkpath(service->cacheDirectory())) return false;
                // The title needs a second line in a narrow window, which makes the card taller.
                QFile show(seed("https://api.tvmaze.com/shows/1"));
                if (!show.open(QIODevice::WriteOnly)) return false;
                show.write(QJsonDocument(QJsonObject{{"id", 1}, {"name", "A Series Whose Title Takes a Second Line"},
                    {"image", QJsonObject{{"original", poster}}}}).toJson());
                show.close();
                QImage picture(2000, 3000, QImage::Format_RGB32);
                picture.fill(Qt::magenta);
                if (!picture.save(seed(poster), "JPG")) return false;
                service->setOption("hints", true); // Choosing the match first avoids a search.
                service->selection(moved, 1);
                service->setOption("highResolution", true);
                service->setOption("posters", true);
                const auto before = window.size();
                window.resize(1000, before.height());
                // Enough pixels both ways, and at most one step more. The implicit size is the decoded one in points.
                const auto fits = [&] {
                    auto *art = cardChild("historyArtwork");
                    return art && art->property("status").toInt() == 1
                        && art->implicitWidth() >= art->width() - 1 && art->implicitHeight() >= art->height() - 1
                        && (art->implicitWidth() <= art->width() + 2 || art->implicitHeight() <= art->height() + 66);
                };
                if (!until("a large poster is decoded at about its card's size", fits)) return false;
                auto *art = cardChild("historyArtwork");
                const auto magenta = [&] {
                    const auto color = capture().pixelColor(art->mapToScene({art->width() / 2, art->height() / 2}).toPoint());
                    return color.red() > 200 && color.green() < 60 && color.blue() > 200;
                };
                if (!until("the poster fills its card", magenta)) return false;
                QList<QSize> sizes{art->property("sourceSize").toSize()};
                const bool retains = art->property("retainWhileLoading").isValid();
                for (int width = 1000; width >= 600; width -= 4) {
                    window.resize(width, before.height());
                    processSmokeEvents();
                    const auto size = art->property("sourceSize").toSize();
                    if (size != sizes.last()) sizes << size;
                    if (!retains || magenta()) continue;
                    qCritical() << "FAIL the poster stays up while the window is resized" << width << size;
                    return false;
                }
                if (sizes.size() > 3) {
                    qCritical() << "FAIL resizing the window rarely decodes the poster again" << sizes;
                    return false;
                }
                qInfo() << "PASS the poster stays up while the window is resized, decoded for" << sizes;
                if (!until("a resized card still has a poster of about its size", fits)) return false;
                window.resize(before);
                service->clearCache(true);
                service->disable();
                if (!until("the card shows its still again without posters", [&] {
                    auto *still = cardChild("historyStill");
                    return still && still->isVisible();
                })) return false;
            }
            // The folder moves on the drive. Locating it keeps what was watched.
            const auto renamed = again + "/Show/S3";
            if (!until("the folder moves", [&] { return QDir().rename(again + "/Show/Season 3", renamed); })) return false;
            history.refresh();
            if (!until("a moved folder offers the same Locate Folder button as an unplugged drive", [&] {
                auto *locate = cardChild("locateFolder");
                return onlyCard()["place"] == "missing" && locate && locate->isVisible() && locateLook() == unpluggedLook;
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".history-moved.png");
            // A file the chosen folder doesn't hold keeps its own card.
            const auto lost = again + "/Show/Season 3/Show S03E99.mkv";
            history.opened(lost, 12, 0, {}, false, {}, {}, mountedAt(again)().first());
            history.opened(again + "/Show/Season 3/Show S03E07.mkv", 12, 0, {}, false, {}, {}, mountedAt(again)().first());
            bool relocated = true;
            history.relocate(again + "/Show/Season 3", again + "/Show", [&relocated](bool found) { relocated = found; });
            if (relocated) {
                qCritical("FAIL History attached a folder without its files");
                return false;
            }
            history.relocate(again + "/Show/Season 3", renamed, [&relocated](bool found) { relocated = found; });
            if (!relocated) return false;
            if (!until("a located folder resumes where History left off and leaves files it lacks", [&] {
                const auto groups = history.groups();
                if (groups.size() != 2) return false;
                const auto found = groups.first().toMap(), left = groups.last().toMap();
                return found["available"].toBool() && found["path"] == renamed + "/Show S03E07.mkv"
                    && found["percent"].toInt() == 50 && PlaybackStore().load(renamed + "/Show S03E07.mkv").resumePosition() == 6
                    && left["path"] == lost && left["place"] == "missing";
            })) return false;
            history.setVolumes();
            history.clear();
            if (QDir(HistoryStills::folder()).exists()) {
                qCritical("FAIL Clearing History keeps card stills");
                return false;
            }
        }
