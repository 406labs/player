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
            // Two that overlap a little both stay, such as when only one of them has its exact end yet.
            segments->receive({{{0, 9.5}, Kind::Intro}, {{9, 14}, Kind::Break}, {{20, 30}, Kind::Outro}}, false);
            if (segments->ranges().size() != 3 || segments->ranges()[1].toMap()["end"] != 14.) {
                qCritical() << "FAIL segments next to each other both stay" << segments->ranges();
                return false;
            }
            // The same with automatic skipping, for an intro at the very start, and for a break that playback reaches.
            // An intro is skipped once each time its file is opened.
            segments->assume(intro, {});
            segments->setProperty("autoIntro", true);
            player.openAt(intro, 0);
            if (!until("the file starts again with nothing known", [&] {
                return player.loaded && player.position > .05 && player.position < 1 && segments->ranges().isEmpty();
            })) return false;
            segments->receive(first, false);
            if (!until("an intro at the start is skipped before the others are known", [&] {
                return player.position >= 9 && player.position < 11 && feedbackMessage->property("text") == "Intro skipped";
            })) return false;
            segments->setProperty("autoIntro", false);
            segments->receive(third, false);
            if (!until("a break gets its button as soon as it plays", [&] {
                if (player.position < 12 && segments->ranges().size() != 1) return false;
                return player.position < 13 && segments->active() == 4 && segments->ranges().size() == 2;
            })) return false;
            // The picture of a segment can give better times while the next one is still compared. They count at once.
            const auto known = [&](double from, double to) {
                return QList<EpisodeAudio::Segment>{{{0, 9}, Kind::Intro}, {{from, to}, Kind::Break}, {{20, 30}, Kind::Outro}};
            };
            const auto opened = [&](double at) {
                segments->assume(intro, {});
                player.openAt(intro, at);
                return until("the file is open again", [&] {
                    return player.loaded && player.position > at && player.position < at + 1 && segments->ranges().isEmpty();
                });
            };
            if (!opened(11)) return false;
            segments->receive(known(12, 16), true);
            segments->receive(known(13, 15), false);
            segments->setProperty("autoBreak", true);
            double scene = 0;
            if (!until("a skip takes the better times of a segment", [&] {
                if (player.position < 14) scene = player.position;
                return player.position >= 15 && player.position < 15.9;
            }) || scene < 12.6) { qCritical() << "FAIL the scene before a segment is played to its end" << scene; return false; }
            // Neither a later end nor an earlier one moves playback again.
            double before = player.position;
            for (const double end : {17., 14.5}) {
                segments->receive(known(13, end), false);
                bool steady = true;
                if (!until("playback goes on after a skip", [&] {
                    steady = steady && player.position >= before - .05 && player.position < before + 1;
                    before = player.position;
                    return player.position > (end == 17 ? 15.9 : 16.6);
                }) || !steady) { qCritical() << "FAIL a segment is skipped once" << end << before; return false; }
            }
            // The button also goes to the end that is known by then. None of the breaks below has the middle of this one,
            // or it would count as skipped already.
            segments->setProperty("autoBreak", false);
            if (!opened(12)) return false;
            segments->receive(known(11, 19), true);
            if (!until("a break plays", [&] { return segments->active() == 4; })) return false;
            segments->receive(known(11, 18), false);
            segments->skip();
            if (!until("the button goes to the better end", [&] { return player.position >= 18 && player.position < 18.9; })) return false;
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
            bool played = false;
            if (!until("each break is skipped on its own", [&] {
                played = played || (player.position > 8.7 && player.position < 9.9) || (player.position > 12.7 && player.position < 13.9);
                return player.position > 14.1 && player.position < 16 && feedbackMessage->property("text") == "Break skipped";
            })) return false;
            if (played) { qCritical("FAIL a break played with automatic skipping on"); return false; }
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
            const auto choose = [&](const char *text) {
                rightClickViewport();
                if (!until("the menu has one entry for breaks", [&] {
                    auto *row = item("menuBreaks");
                    return menu->property("opened").toBool() && row && row->isVisible() && row->isEnabled() && row->property("text") == text;
                })) return false;
                click(item("menuBreaks"), .5);
                return until("the menu closes after the choice", [&] { return !menu->property("visible").toBool(); });
            };
            const auto starts = [&] {
                QList<int> list;
                for (const auto &range : segments->ranges()) list << range.toMap()["start"].toInt();
                return list;
            };
            if (!until("paused inside a break", [&] { return player.paused && player.position < 10; }) || !choose("Dismiss break")) return false;
            if (!until("dismissing a break hides only that one", [&] {
                return starts() == QList<int>{0, 12, 16, 20} && segments->active() == 0 && !skip->isVisible();
            })) return false;
            player.open(intro);
            if (!until("a dismissed break stays hidden", [&] { return player.loaded && !player.paused && starts() == QList<int>{0, 12, 16, 20}; }))
                return false;
            player.seek(18.3);
            if (!until("playing between two segments", [&] { return player.position > 18.4 && segments->active() == 0; })) return false;
            if (!choose("Restore breaks") || !until("restoring breaks brings all of them back", [&] {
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
                seen << frameNumber();
                return player.position > 11.1 && player.position < 11.3;
            })) return false;
            if (std::any_of(seen.cbegin(), seen.cend(), [](int number) { return number < 8 || number > 15; }) || !seen.contains(8)) {
                qCritical() << "FAIL a skipped break doesn't show a single frame" << seen;
                return false;
            }
            player.setSpeed(1);
            segments->setProperty("autoBreak", false);
            // Frame by frame, the button comes with the first frame of the break, and goes with the one after it.
            player.togglePause();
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
                for (const auto &[frame, button] : std::as_const(steps)) if (button != ((frame >= 0) == (edge == 10))) {
                    qCritical() << "FAIL the button follows the cut at" << edge << "to the frame" << steps;
                    return false;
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
                // With a store, it also prepares the episode after this one.
                const auto pair = QFileInfo(originalFile).dir().filePath("Pair/Pair S01E0%1.mkv");
                QTemporaryDir store;
                // The first one is compared during a job, so the second one waits until that ends.
                const auto begin = [&](Segments &ahead) {
                    ahead.setBusy(true);
                    bool compared = false;
                    const auto done = QObject::connect(&ahead, &Segments::usedChanged, &ahead, [&] { compared = compared || !ahead.ranges().isEmpty(); });
                    player.open(pair.arg(1));
                    const bool ready = until("an episode is compared during a job", [&] { return compared && player.upcoming == pair.arg(2); });
                    QObject::disconnect(done);
                    const bool waited = ahead.preparing().isEmpty();
                    ahead.setBusy(false);
                    if (ready && waited && ahead.preparing() == pair.arg(2)) return true;
                    qCritical() << "FAIL the next episode is prepared after a job" << waited << ahead.preparing();
                    return false;
                };
                {
                    Segments ahead(player, store.path());
                    if (!begin(ahead)) return false;
                    ahead.setBusy(true);
                    const bool stopped = ahead.preparing().isEmpty();
                    ahead.setBusy(false);
                    if (!stopped || !ahead.preparing().isEmpty()) {
                        qCritical() << "FAIL a job stops preparing an episode, which gets one try" << stopped << ahead.preparing();
                        return false;
                    }
                }
                Segments ahead(player, store.path());
                if (!begin(ahead)) return false;
                player.open(pair.arg(2));
                if (!ahead.preparing().isEmpty()) { qCritical("FAIL opening an episode stops preparing it"); return false; }
                if (!until("the last episode has nothing to prepare", [&] {
                    return player.loaded && player.title == "Pair S01E02.mkv" && ahead.ranges().size() == 1;
                }) || !ahead.preparing().isEmpty()) return false;
            }
            segments->assume(intro, detected);
            player.open(intro);
            if (!until("back in the file with the intro and outro", [&] {
                return player.loaded && !player.paused && player.title == "Intro.mkv" && segments->ranges().size() == 2;
            })) return false;
        }
