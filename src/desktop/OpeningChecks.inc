            // Says which file is opening once that takes a second. Part of DriveChecks.inc, which can stop the drive.
            {
                auto *card = item("openingCard"), *notice = item("historyOpening");
                const auto shown = [&](QQuickItem *where, const QString &path) {
                    return card->isVisible() == (where == card) && notice->isVisible() == (where == notice) && player.openingName == path.section('/', -1);
                };
                const auto gone = [&] { return !card->isVisible() && !notice->isVisible() && player.openingName.isEmpty(); };
                QElapsedTimer since;
                bool early = false;
                QObject::connect(&player, &Playback::openingNameChanged, &watcher, [&] { early |= !player.openingName.isEmpty() && since.elapsed() < 900; });
                static QStringList spoken;
                QAccessible::setActive(true);
                QAccessible::installUpdateHandler([](QAccessibleEvent *event) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
                    if (event->type() == QAccessible::Announcement) spoken << static_cast<QAccessibleAnnouncementEvent *>(event)->message();
#else
                    Q_UNUSED(event);
#endif
                });
                const auto quiet = qScopeGuard([] { QAccessible::installUpdateHandler(nullptr); });

                player.showHistory();
                since.start();
                player.open(episode(1));
                if (!until("a file opens from a drive that answers", [&] { return playing(episode(1)); })) return false;
                if (early || !gone()) { qCritical() << "FAIL a card about a drive that answers" << early << since.elapsed() << player.openingName << card->isVisible() << notice->isVisible(); return false; }

                spoken.clear();
                silent = true;
                since.start();
                player.open(episode(2));
                if (!until("a card over the video says which file is opening", [&] { return shown(card, episode(2)); })) return false;
                if (early || player.path() != episode(1)) { qCritical("FAIL the card shows before the drive has had a second"); return false; }
                player.open(episode(2));
                if (!shown(card, episode(2))) { qCritical("FAIL choosing the same file again takes its card away"); return false; }
                emit player.indicatorRequested("volume", "50%", .5);
                if (!item("feedback")->isVisible() || card->isVisible()) { qCritical("FAIL two notices share a place"); return false; }
                if (!until("the card comes back after another notice", [&] { return !item("feedback")->isVisible() && shown(card, episode(2)); })) return false;
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
                if (spoken != QStringList{"Opening Show S01E02.mkv…"}) { qCritical() << "FAIL a screen reader hears it once" << spoken; return false; }
#endif
                since.start();
                player.open(episode(3));
                if (!gone()) { qCritical("FAIL the card stays for a file that isn't chosen any more"); return false; }
                if (!until("the card names the file chosen last", [&] { return shown(card, episode(3)); })) return false;
                silent = false;
                if (!until("the card goes once the file opens", [&] { return playing(episode(3)) && gone(); })) return false;

                // Its drive can also stop after it has answered, while mpv reads the file.
                std::unique_ptr<mpv_handle, decltype(&mpv_destroy)> holder(mpv_create_client(player.handle(), "opening"), mpv_destroy);
                if (!holder || mpv_hook_add(holder.get(), 1, "on_load", 0) < 0) return false;
                std::uint64_t held = 0;
                since.start();
                player.open(episode(1));
                if (!until("the card shows while mpv opens the file", [&] {
                    for (const auto *event = mpv_wait_event(holder.get(), 0); event->event_id != MPV_EVENT_NONE; event = mpv_wait_event(holder.get(), 0))
                        if (event->event_id == MPV_EVENT_HOOK) held = static_cast<mpv_event_hook *>(event->data)->id;
                    return held && shown(card, episode(1)) && player.path() == episode(1) && !player.loaded;
                })) return false;
                // mpv then still has to read the first picture.
                bool stays = false;
                QObject ready;
                QObject::connect(&player, &Playback::mediaReady, &ready, [&] { stays = shown(card, episode(1)); });
                mpv_hook_continue(holder.get(), held);
                holder.reset();
                if (!until("the card goes once the file plays", [&] { return playing(episode(1)) && gone(); })) return false;
                if (!stays) { qCritical("FAIL the card stays until the file's first picture"); return false; }

                player.showHistory();
                silent = true;
                since.start();
                player.open(episode(2));
                if (!until("History says which file is opening", [&] { return shown(notice, episode(2)); })) return false;
                const auto *list = item("historyList");
                if (list->mapToScene({0, list->height()}).y() > notice->mapToScene({}).y()) { qCritical("FAIL History's list ends above the notice"); return false; }
                player.showHistory();
                if (!gone()) { qCritical("FAIL going back to History leaves the notice"); return false; }
                // Long names are cut, down to the smallest window.
                const auto size = window.size();
                window.resize(320, 200);
                const auto fits = [&](QQuickItem *where) {
                    const auto place = where->mapRectToScene(QRectF(0, 0, where->width(), where->height()));
                    return QRectF(8, 8, window.width() - 16, window.height() - 16).contains(place);
                };
                const auto lengthy = drive + "/" + QString("Name ").repeated(40) + ".mkv";
                since.start();
                player.open(lengthy);
                if (!until("a long name fits a small window in History", [&] { return shown(notice, lengthy) && fits(notice); })) return false;
                silent = false;
                while (player.opening() && since.elapsed() < 12000) processSmokeEvents(), QThread::msleep(2);
                if (player.error.isEmpty() || !gone()) { qCritical() << "FAIL the notice goes when the file is missing" << player.error << player.openingName; return false; }
                player.dismissError();
                player.open(episode(1));
                if (!until("a video plays in a small window", [&] { return playing(episode(1)); })) return false;
                silent = true;
                since.start();
                player.open(lengthy);
                if (!until("a long name fits a small window over the video", [&] { return shown(card, lengthy) && fits(card); })) return false;
                player.showHistory();
                silent = false;
                window.resize(size);
                if (early) { qCritical("FAIL a file counts as slow within a second"); return false; }
            }
