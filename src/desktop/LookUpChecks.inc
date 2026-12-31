            // Looks for places that a cut file doesn't have, close to the end, and while another file opens.
            const QDir folder(QFileInfo(originalFile).dir().filePath("Early"));
            const auto whole = folder.filePath("5 Whole.mkv"), cut = folder.filePath("2 Cut.mkv");
            const auto saved = [](const QString &file) { return PlaybackStore().load(file).position; };
            const auto at = [&](const QString &file, double seconds) {
                return player.loaded && player.mediaPath() == file && std::abs(player.position - seconds) < 1;
            };
            // Where someone was before, or negative.
            const auto pausedAt = [&](const QString &file, double seconds) {
                player.openAt(file, seconds);
                if (!until("a place to look something up from", [&] { return at(file, seconds) && !player.paused; })) return -1.;
                player.togglePause();
                return stopped("it stays there") ? player.position : -1.;
            };
            const auto from = [&](const QString &file, double place) {
                return player.lookingUp() && player.lookedFrom()["path"] == file && std::abs(player.lookedFrom()["position"].toDouble() - place) < .1;
            };
            // The missing part starts at 13.6 s. A cut MKV file shows its last picture there, and stops. A cut MP4 file has
            // nothing to show, so playback goes on where it was, or starts over.
            const auto misses = [&](const char *name, const QString &cut, double wanted, double least, double most, const QString &file, double place, double kept) {
                const bool stops = cut.endsWith("mkv");
                const auto there = [&] {
                    return player.loaded && player.mediaPath() == cut && player.lookingUp() && player.paused == stops &&
                        player.position >= (stops ? 13 : least) && player.position < (stops ? 14 : most);
                };
                player.lookUp(cut, wanted);
                if (!until(name, there) || !scansDone("nothing else opens") || !there()) return false;
                if (from(file, place) && player.nextFile.isEmpty() && std::abs(saved(file) - place) < .1 && std::abs(saved(cut) - kept) < .1 &&
                    History().lastVideo()["path"] == file) return true;
                qCritical() << "FAIL a missing place changes nothing" << player.lookedFrom() << place << saved(file) << saved(cut) << kept << History().lastVideo();
                return false;
            };
            const auto returns = [&](const char *name, const QString &file, double place) {
                player.goBack();
                return until(name, [&] { return at(file, place) && !player.lookingUp() && std::abs(saved(file) - place) < 1; });
            };
            player.setVideoPolicy("always");
            for (const auto &name : {"2 Cut.mkv", "3 Cut.mp4"}) {
                const auto file = folder.filePath(name);
                const double kept = pausedAt(file, 4), place = pausedAt(whole, 9);
                if (kept < 0 || place < 0 || !misses("a line in the missing part of another file", file, 20, 0, 3, whole, place, kept) ||
                    !misses("a line close to its stated end", file, 33, 0, 5, whole, place, kept) ||
                    !returns("the way back still leads to the old place", whole, place)) return false;
                if (std::abs(saved(file) - kept) > .1) { qCritical() << "FAIL the cut file keeps its place" << saved(file) << kept; return false; }
                const double here = pausedAt(file, 5);
                if (here < 0 || !misses("a line in the missing part of the open file", file, 20, here - .1, here + 2, file, here, here) ||
                    !misses("a line close to the stated end of the open file", file, 33, here - .1, here + 4, file, here, here) ||
                    !returns("its way back leads to the old place", file, here)) return false;
                player.togglePause();
            }

            // Nothing has played there yet when it goes back, and the place still counts.
            player.setVideoPolicy("never");
            const double late = pausedAt(whole, 31);
            player.lookUp(whole, 10);
            if (late < 0 || !until("a line far before that plays", [&] { return at(whole, 10) && player.position > 10.1 && player.lookingUp(); })) return false;
            player.goBack();
            if (std::abs(saved(whole) - late) > .1) { qCritical() << "FAIL a place close to the end stays" << saved(whole) << late; return false; }
            if (!until("the way back leads close to the end", [&] { return at(whole, late) && !player.lookingUp(); })) return false;

            const double before = saved(cut);
            bool chosen = false;
            const auto choosing = QObject::connect(&player, &Playback::changed, &player, [&] {
                if (chosen || player.loaded || player.mediaPath() != cut) return;
                chosen = true;
                player.lookUp(whole, 12);
            });
            player.open(cut);
            const bool shown = until("a line is chosen while another file still opens", [&] { return chosen && at(whole, 12) && player.lookingUp(); });
            QObject::disconnect(choosing);
            if (!shown) return false;
            if (!from(cut, before)) { qCritical() << "FAIL the way back leads to where that file would have opened" << player.lookedFrom() << before; return false; }
            if (!returns("it does", cut, before)) return false;
