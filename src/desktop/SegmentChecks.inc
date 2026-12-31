        {
            using EpisodeAudio::Kind;
            auto *skip = item("skipSegment");
            segments->setProperty("autoIntro", false);
            // Player reads one episode after the other. What plays gets its button at once, and the other marks wait.
            segments->assume(intro, {});
            player.seek(1);
            if (!until("nothing is marked before anything is known", [&] {
                return player.position > 1.05 && player.position < 3 && segments->ranges().isEmpty() && !skip->isVisible();
            })) return false;
            const QList<EpisodeAudio::Segment> first{{{0, 9}, Kind::Intro}}, second{{{0, 9}, Kind::Intro}, {{20, 30}, Kind::Outro}},
                third{{{0, 9}, Kind::Intro}, {{12, 14}, Kind::Break}, {{20, 30}, Kind::Outro}};
            segments->receive(first, false);
            const bool alone = segments->active() == 1 && segments->ranges().size() == 1;
            segments->receive(second, false);
            segments->receive(third, false);
            const bool waited = segments->ranges().size() == 1;
            segments->receive(third, true);
            if (!alone || !waited || segments->ranges().size() != 3) {
                qCritical() << "FAIL marks come up together, and what plays doesn't wait" << alone << waited << segments->ranges();
                return false;
            }
            // Better times for two segments next to each other. Both stay.
            const auto pair = [&](double first, double edge, double last) {
                return QList<EpisodeAudio::Segment>{{{first, edge}, Kind::Break}, {{edge, last}, Kind::Break}};
            };
            const auto starts = [&] {
                QList<int> list;
                for (const auto &range : segments->ranges()) list << range.toMap()["start"].toInt();
                return list;
            };
            segments->receive(pair(8, 13, 18), true);
            segments->receive(pair(8, 14, 18), false);
            if (starts() != QList<int>{8, 14}) {
                qCritical() << "FAIL segments next to each other both stay" << segments->ranges();
                return false;
            }
            // Every time that playback goes through, so nothing depends on how often this looks at it.
            QList<double> times;
            QObject recorder;
            QObject::connect(&player, &Playback::changed, &recorder, [&] {
                if (times.isEmpty() || times.last() != player.position) times << player.position;
            });
            // Whether the last jump went from around one time right to another one.
            const auto jumped = [&](double from, double to) {
                int i = int(times.size())-1;
                while (i > 0 && times[i] < times[i-1] + 1) --i;
                if (i > 0 && std::abs(times[i-1] - from) < .5 && times[i] > to - .01 && times[i] < to + .5) return true;
                qCritical() << "FAIL a jump from" << from << "to" << to << times;
                return false;
            };
            // The file from its start, paused at a time and with nothing known. An intro is skipped once each time.
            const auto opened = [&](double at) {
                segments->assume(intro, {});
                player.openAt(intro, at);
                if (!until("the file is open again with nothing known", [&] { return player.loaded && player.position > 0 && segments->ranges().isEmpty(); }))
                    return false;
                if (!player.paused) player.togglePause();
                player.seek(at);
                if (!stopped("it waits there") || std::abs(player.position - at) > .05) return false;
                times = {player.position};
                return true;
            };
            // The same with automatic skipping, for an intro at the very start, and for a break that playback reaches.
            if (!opened(0)) return false;
            segments->setProperty("autoIntro", true);
            player.togglePause();
            if (!until("it plays", [&] { return !player.paused && player.position > 0; })) return false;
            const double from = player.position;
            segments->receive(first, false);
            if (!until("an intro at the start is skipped before the others are known", [&] {
                return player.position >= 9 && feedbackMessage->property("text") == "Intro skipped";
            }) || !jumped(from, 9)) return false;
            segments->setProperty("autoIntro", false);
            double marked = -1;
            {
                QObject marks;
                QObject::connect(segments, &Segments::rangesChanged, &marks, [&] {
                    if (marked < 0 && segments->ranges().size() > 1) marked = player.position;
                });
                segments->receive(third, false);
                if (!until("a break gets its button", [&] { return segments->active() == 4; })) return false;
            }
            if (marked < 12 || marked > 12.5 || segments->ranges().size() != 2) {
                qCritical() << "FAIL a break gets its mark as soon as it plays, and not before" << marked << segments->ranges();
                return false;
            }
            // The picture of a segment can give better times while the next one is still compared. They count at once.
            const auto known = [&](double from, double to) {
                return QList<EpisodeAudio::Segment>{{{0, 9}, Kind::Intro}, {{from, to}, Kind::Break}, {{20, 30}, Kind::Outro}};
            };
            if (!opened(11)) return false;
            segments->receive(known(12, 16), true);
            segments->receive(known(13, 15), false);
            segments->setProperty("autoBreak", true);
            player.togglePause();
            if (!until("a break is skipped with its better times", [&] { return player.position >= 15; })) return false;
            if (!jumped(13, 15)) return false;
            // Neither a later end nor an earlier one moves playback again.
            times = {player.position};
            segments->receive(known(13, 17), false);
            if (!until("playback goes on after a skip", [&] { return player.position > 15.7; })) return false;
            segments->receive(known(13, 14.5), false);
            if (!until("and after another correction", [&] { return player.position > 16.4; })) return false;
            for (int i = 1; i < times.size(); ++i) if (times[i] < times[i-1] || times[i] > times[i-1] + 1) {
                qCritical() << "FAIL a segment is skipped once" << times;
                return false;
            }
            // The button also goes to the end that is known by then.
            segments->setProperty("autoBreak", false);
            if (!opened(12)) return false;
            segments->receive(known(11, 19), true);
            if (segments->active() != 4) { qCritical("FAIL a break has its button while playback is paused in it"); return false; }
            segments->receive(known(11, 18), false);
            segments->skip();
            if (!until("the button goes to the better end", [&] { return player.position >= 18; }) || player.position > 18.5) return false;
            // While it shows, no better times take it away: neither an end that has passed nor a start that is still to come.
            for (const bool settled : {false, true}) {
                if (!opened(13)) return false;
                bool shown = true;
                QObject button;
                QObject::connect(segments, &Segments::activeChanged, &button, [&] { shown = shown && segments->active() == 4; });
                const auto marks = [&](double from, double to) {
                    const auto range = segments->ranges().value(1).toMap();
                    return segments->active() == 4 && range["start"].toDouble() == from && range["end"].toDouble() == to;
                };
                segments->receive(known(12, 15), true);
                shown = segments->active() == 4;
                segments->receive(known(12, 12.5), settled);
                const bool ended = marks(12, 15);
                // These come while it waits, and count as soon as playback gets there.
                segments->receive(known(13.5, 15.5), settled);
                const bool starts = marks(12, 15);
                player.togglePause();
                if (!until("the better times count once playback is there", [&] { return player.position > 13.6; })) return false;
                const bool moved = marks(13.5, 15.5);
                segments->receive(known(13.5, 13.55), settled);
                const bool stayed = marks(13.5, 15.5) && shown;
                player.seek(16.5);
                if (!until("they count as well once playback has left", [&] { return player.position > 16.5 && segments->active() == 0; })) return false;
                if (const auto range = segments->ranges().value(1).toMap(); !ended || !starts || !moved || !stayed || range["end"].toDouble() != 13.55) {
                    qCritical() << "FAIL a button that shows stays" << settled << ended << starts << moved << stayed << segments->ranges();
                    return false;
                }
            }
            // Automatic skipping goes to the end that is known when it starts. Whatever comes right before or after that, it
            // skips once and never goes back.
            for (const bool settled : {false, true})
                for (const auto &better : {std::pair(known(12.5, 15.5), known(12, 14)), std::pair(known(13, 15), known(12.5, 17)),
                                           std::pair(known(12, 14.5), known(13, 16))}) {
                    const auto &before = better.first, &after = better.second;
                    if (!opened(11.5)) return false;
                    segments->receive(known(12, 15), true);
                    segments->receive(before, settled);
                    const auto to = before[1].span;
                    segments->setProperty("autoBreak", true);
                    {
                        // The first moment after the skip.
                        QObject listener;
                        QObject::connect(&player, &Playback::indicatorRequested, &listener, [&] {
                            QMetaObject::invokeMethod(segments, [&] { segments->receive(after, settled); }, Qt::QueuedConnection);
                        });
                        player.togglePause();
                        if (!until("a break is skipped with its latest times", [&] { return player.position >= to.second; })) return false;
                    }
                    if (!until("playback goes on after it", [&] { return player.position > 17.5; })) return false;
                    segments->setProperty("autoBreak", false);
                    int jumps = 0;
                    bool back = false;
                    for (int i = 1; i < times.size(); ++i) { jumps += times[i] > times[i-1] + 1; back |= times[i] < times[i-1]; }
                    if (jumps != 1 || back) {
                        qCritical() << "FAIL better times around a skip don't repeat it" << settled << to << jumps << back << times;
                        return false;
                    }
                }
            // Better times can move a segment over the middle of the one next to it, which was skipped or dismissed.
            // That stays with the one it was meant for.
            if (!opened(9)) return false;
            segments->receive(pair(8, 13, 18), true);
            segments->skip();
            if (!stopped("the first of two breaks is skipped")) return false;
            segments->receive(pair(8, 10.3, 18), false);
            segments->setProperty("autoBreak", true);
            player.togglePause();
            if (!until("the second one is still skipped", [&] { return player.position >= 18; }) || !jumped(13, 18)) return false;
            segments->setProperty("autoBreak", false);
            if (!opened(9)) return false;
            segments->receive(pair(8, 13, 18), true);
            segments->toggle(4);
            const auto dismissed = starts();
            segments->receive(pair(8, 10.3, 18), false);
            const auto corrected = starts();
            if (!opened(9)) return false;
            segments->receive(pair(8, 10.3, 18), true);
            const auto later = starts();
            segments->toggle(4);
            if (dismissed != QList<int>{13} || corrected != QList<int>{10} || later != corrected || starts() != QList<int>{8, 10}) {
                qCritical() << "FAIL a dismissed break stays the same one" << dismissed << corrected << later << starts();
                return false;
            }
            // Another audio track has its own delay. The segments of the last one don't move by it.
            const auto choose = [&](const QVariant &track, double delay) {
                player.chooseTrack(true, track.toMap()["trackId"].toInt());
                return until("an audio track has its own delay", [&] {
                    for (const auto &item : std::as_const(player.audioTracks))
                        if (item.toMap()["selected"].toBool()) return item.toMap()["trackId"] == track.toMap()["trackId"] && player.audioDelay == delay;
                    return false;
                });
            };
            const auto one = player.audioTracks.first(), two = player.audioTracks.last();
            if (!choose(two, 0)) return false;
            player.setDelay(true, -2);
            if (!choose(two, -2) || !choose(one, 0)) return false;
            // The change of the track is through by now.
            if (!until("nothing is known about this track", [&] { return segments->ranges().isEmpty(); })) return false;
            segments->receive(pair(10, 13, 18), true);
            if (!until("two breaks are marked", [&] { return segments->ranges().size() == 2; })) return false;
            bool moved = false;
            {
                QObject marks;
                QObject::connect(segments, &Segments::rangesChanged, &marks, [&] { moved = moved || !segments->ranges().isEmpty(); });
                if (!choose(two, -2)) return false;
            }
            if (moved || !segments->ranges().isEmpty()) {
                qCritical() << "FAIL another audio track starts without the segments of the last one" << moved << segments->ranges();
                return false;
            }
            player.setDelay(true, 0);
            if (!choose(one, 0)) return false;
            player.togglePause();
            segments->assume(intro, {{{0, 4}, Kind::Intro}, {{8, 10}, Kind::Break}, {{12, 14}, Kind::Break},
                                     {{16, 18}, Kind::Break}, {{20, 30}, Kind::Outro}});
            segments->setProperty("autoBreak", true);
            player.seek(1);
            if (!until("an intro only gets a button while just breaks are skipped on their own", [&] {
                return player.position > 2 && player.position < 4 && segments->active() == 1 && segments->ranges().size() == 5;
            })) return false;
            // Its 10 seconds are the shortest a segment can be.
            segments->setProperty("autoOutro", true);
            player.setSpeed(.25);
            player.seek(20.1);
            if (!until("a short outro is skipped on its own", [&] {
                return player.position > 29.9 && player.position < 31 && feedbackMessage->property("text") == "Outro skipped";
            })) return false;
            player.setSpeed(1);
            segments->setProperty("autoOutro", false);
            player.seek(7.5);
            times.clear();
            if (!until("each break is skipped on its own", [&] {
                return player.position > 14.1 && player.position < 16 && feedbackMessage->property("text") == "Break skipped";
            })) return false;
            if (std::any_of(times.cbegin(), times.cend(), [](double time) { return (time > 8.7 && time < 9.9) || (time > 12.7 && time < 13.9); })) {
                qCritical() << "FAIL a break played with automatic skipping on" << times;
                return false;
            }
            segments->setProperty("autoBreak", false);
            if (!until("a break only gets a button while nothing is skipped on its own", [&] {
                return player.position > 16.7 && player.position < 18 && segments->active() == 4 &&
                    skip->isVisible() && skip->property("text") == "Skip Break";
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".breaks.png");
            // Keys only reach shortcuts in a real, active window, so this runs what I is bound to.
            auto *skipKey = root.findChild<QObject *>("skipKey");
            if (!skipKey || !skipKey->property("enabled").toBool() || skipKey->property("sequence") != "I" ||
                !QMetaObject::invokeMethod(skipKey, "activated")) {
                qCritical("FAIL I is bound to skipping");
                return false;
            }
            if (!until("I skips a break", [&] { return player.position >= 18 && segments->active() == 0; })) return false;
            segments->setProperty("autoBreak", true);
            const auto watch = [&] {
                player.seek(8.2);
                return until("seeking back allows watching a break", [&] {
                    return player.position > 8.5 && player.position < 10 && segments->active() == 4;
                });
            };
            if (!watch()) return false;
            click(skip, .5);
            if (!until("the button skips a break", [&] { return player.position >= 10 && player.position < 12 && segments->active() == 0; }) || !watch())
                return false;

            player.togglePause();
            auto *menu = root.findChild<QObject *>("playbackMenu");
            const auto pick = [&](const char *text) {
                rightClickViewport();
                if (!until("the menu has one entry for breaks", [&] {
                    auto *row = item("menuBreaks");
                    return menu->property("opened").toBool() && row && row->isVisible() && row->isEnabled() && row->property("text") == text;
                })) return false;
                click(item("menuBreaks"), .5);
                return until("the menu closes after the choice", [&] { return !menu->property("visible").toBool(); });
            };
            if (!until("paused inside a break", [&] { return player.paused && player.position < 10; }) || !pick("Dismiss break")) return false;
            if (!until("dismissing a break hides only that one", [&] {
                return starts() == QList<int>{0, 12, 16, 20} && segments->active() == 0 && !skip->isVisible();
            })) return false;
            player.open(intro);
            if (!until("a dismissed break stays hidden", [&] { return player.loaded && !player.paused && starts() == QList<int>{0, 12, 16, 20}; }))
                return false;
            player.seek(18.3);
            if (!until("playing between two segments", [&] { return player.position > 18.4 && segments->active() == 0; })) return false;
            if (!pick("Restore breaks") || !until("restoring breaks brings all of them back", [&] {
                return starts() == QList<int>{0, 8, 12, 16, 20};
            })) return false;
            // A break from 10 to 11 seconds has the frames 240 to 263, and the 8 on each side of it have the numbers
            // 8 to 15. Slowed down, each frame stays long enough to be seen.
            segments->assume(intro, {{{10, 11}, Kind::Break, true, true}});
            player.setSpeed(.25);
            player.seek(9.75);
            QSet<int> seen;
            if (!until("the scene before the break is drawn", [&] { return frameNumber() >= 8 && frameNumber() <= 15; })) return false;
            if (!until("a break is skipped at its cuts", [&] {
                // The number of frames after the break only fits until a third of a second later.
                if (const int number = frameNumber(); player.position < 11.3) seen << number;
                return player.position > 11.1;
            })) return false;
            if (std::any_of(seen.cbegin(), seen.cend(), [](int number) { return number < 8 || number > 15; }) || !seen.contains(8)) {
                qCritical() << "FAIL a skipped break doesn't show a single frame" << seen;
                return false;
            }
            player.setSpeed(1);
            segments->setProperty("autoBreak", false);
            // Frame by frame, the button comes with the first frame of the break, and goes with the one after it. With a
            // variable frame rate, a cut can be much closer to the frame before it than the frame rate says.
            player.togglePause();
            for (const double late : {0., .015}) {
                segments->assume(intro, {{{10 + late, 11 + late}, Kind::Break, true, true}});
                for (const double edge : {10., 11.}) {
                    player.seek(edge - 2.5/24);
                    // Between two frames, so the position only is one of a frame after the seek.
                    if (!until("paused just before a cut", [&] {
                        const double frames = (player.position - edge)*24;
                        return player.paused && qAbs(frames) < 3.1 && qAbs(frames - qRound(frames)) < .1;
                    })) return false;
                    QList<QPair<int, bool>> steps;
                    for (int i = 0; i < 4; ++i) {
                        const double before = player.position;
                        player.navigation.frame(1);
                        if (!until("a step shows the next frame", [&] { return player.position > before; })) return false;
                        steps << qMakePair(qRound((player.position - edge)*24), segments->active() == 4);
                    }
                    for (const auto &[frame, button] : std::as_const(steps)) if (button != ((frame >= (late > 0 ? 1 : 0)) == (edge == 10))) {
                        qCritical() << "FAIL the button follows the cut at" << edge + late << "to the frame" << steps;
                        return false;
                    }
                }
            }
            player.togglePause();
            // Player finds this one itself, by comparing the two files.
            segments->setProperty("autoIntro", true);
            player.open(QFileInfo(originalFile).dir().filePath("Pair/Pair S01E02.mkv"));
            if (!until("an intro that only one other episode has is skipped on its own", [&] {
                return player.loaded && player.position > 36 && player.position < 45 && segments->ranges().size() == 1 &&
                    segments->active() == 0 && feedbackMessage->property("text") == "Intro skipped";
            })) return false;
            {
                // A failure says which programs still run. On GitHub's Windows runner, FFmpeg can do its work and then
                // never end (#405).
                auto &plainUntil = until;
                auto until = [&](const char *name, auto passed) {
                    if (plainUntil(name, passed)) return true;
                    for (const auto &line : stillRunning()) qCritical().noquote() << line;
                    return false;
                };
                // With a store, it also prepares the episode after this one.
                const auto file = QFileInfo(originalFile).dir().filePath("Pair/Pair S01E0%1.mkv");
                QTemporaryDir store;
                // How many episodes have an intro whose picture was compared.
                const auto compared = [&] {
                    const QDir saved(store.filePath("signatures-v3"));
                    qsizetype count = 0;
                    for (const auto &name : saved.entryList({"*.theme"})) {
                        QFile theme(saved.filePath(name));
                        if (theme.open(QFile::ReadOnly)) count += theme.readAll().count("\"settled\":true");
                    }
                    return count;
                };
                // Opens an episode and waits until everything about it is known.
                const auto open = [&](Segments &ahead, int episode) {
                    bool done = false;
                    QObject listener;
                    QObject::connect(&ahead, &Segments::usedChanged, &listener, [&] { done = done || !ahead.ranges().isEmpty(); });
                    player.open(file.arg(episode));
                    return until("an episode is compared", [&] { return done && player.loaded && player.upcoming == (episode == 1 ? file.arg(2) : QString()); });
                };
                // The first one is compared during a job, so the second one waits until that ends.
                const auto begin = [&](Segments &ahead) {
                    ahead.setBusy(true);
                    if (!open(ahead, 1)) return false;
                    const bool waited = ahead.preparing().isEmpty();
                    ahead.setBusy(false);
                    if (waited && ahead.preparing() == file.arg(2)) return true;
                    qCritical() << "FAIL the next episode is prepared after a job" << waited << ahead.preparing();
                    return false;
                };
                const auto idle = [&](Segments &ahead) { return until("nothing is read any more", [&] { return !ahead.working(); }); };
                {
                    Segments ahead(player, store.path());
                    if (!begin(ahead)) return false;
                    ahead.setBusy(true);
                    const bool stops = ahead.preparing().isEmpty();
                    ahead.setBusy(false);
                    if (!stops || !ahead.preparing().isEmpty() || !idle(ahead) || compared() != 1) {
                        qCritical() << "FAIL a job stops preparing an episode, which gets one try" << stops << ahead.preparing() << compared();
                        return false;
                    }
                }
                {
                    Segments ahead(player, store.path());
                    if (!begin(ahead)) return false;
                    player.open(intro);
                    if (!ahead.preparing().isEmpty() || !idle(ahead) || compared() != 1) {
                        qCritical() << "FAIL opening a file stops preparing an episode" << ahead.preparing() << compared();
                        return false;
                    }
                }
                Segments ahead(player, store.path());
                if (!begin(ahead) || !idle(ahead)) return false;
                if (compared() != 2) { qCritical() << "FAIL the next episode is compared before it's opened" << compared(); return false; }
                if (!open(ahead, 2)) return false;
                if (!ahead.preparing().isEmpty()) { qCritical("FAIL the last episode has nothing to prepare"); return false; }
            }
            segments->assume(intro, detected);
            player.open(intro);
            if (!until("back in the file with the intro and outro", [&] {
                return player.loaded && !player.paused && player.title == "Intro.mkv" && segments->ranges().size() == 2;
            })) return false;
        }
