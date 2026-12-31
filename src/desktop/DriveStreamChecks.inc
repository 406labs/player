            // The drive stops while mpv reads a file from it, and only for that file. mpv has to let go of it for the next
            // one. Part of DriveChecks.inc.
            {
                static std::atomic_bool stopped = false;
                static std::atomic_int waiting = 0;
                player.showHistory();
                DriveStream::asking = [](const std::string &path) {
                    if (path.find("/Show S01E01.mkv") == std::string::npos) return;
                    ++waiting;
                    while (stopped) QThread::msleep(2);
                    --waiting;
                };
                const auto again = qScopeGuard([] { stopped = false; });
                const auto released = [&](const char *name) {
                    stopped = false;
                    return until(name, [] { return !DriveStream::leftBehind(); });
                };
                player.open(episode(1));
                if (!until("a video plays from the drive before that stops", [&] { return playing(episode(1)); })) return false;
                player.seek(6);
                if (!until("it plays from a place to come back to", [&] { return playing(episode(1)) && player.position > 6.1; })) return false;
                stopped = true;
                player.seek(10);
                if (!until("mpv waits for the drive that stopped", [] { return waiting > 0; })) return false;
                player.open(episode(2));
                if (!until("another video plays although mpv waits for the first one's drive", [&] { return playing(episode(2)); }) || !waiting) return false;
                if (!released("the first video is closed once its drive answers")) return false;

                // mpv gets no answer at all about the file, which has a saved place.
                stopped = true;
                player.open(episode(1));
                auto *card = item("openingCard");
                if (!until("the card says that the video is opening", [&] { return card->isVisible() && player.openingName == "Show S01E01.mkv"; })) return false;
                QElapsedTimer clock;
                clock.start();
                while (clock.elapsed() < 1000) processSmokeEvents(), QThread::msleep(5);
                if (!card->isVisible() || player.loaded || !waiting) { qCritical() << "FAIL the card stays while the drive is silent" << player.loaded << waiting; return false; }
                player.open(episode(3));
                if (!until("another video plays instead, without the card", [&] { return playing(episode(3)) && !card->isVisible(); }) || !waiting) return false;
                if (!released("the video that never opened is closed too")) return false;
                player.open(episode(1));
                if (!until("the first video goes on at its place", [&] { return playing(episode(1)); })) return false;
                if (player.position < 5.9) { qCritical() << "FAIL a silent drive loses the place" << player.position; return false; }
            }
