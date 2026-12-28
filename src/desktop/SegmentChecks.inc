        {
            using EpisodeAudio::Kind;
            auto *skip = item("skipSegment");
            // Two breaks that Player is sure about, and an intro and a break that it isn't.
            segments->assume(intro, {{{0, 4}, Kind::Intro, 0, false}, {{8, 10}, Kind::Break, 8, true}, {{12, 14}, Kind::Break, 12, true},
                                     {{16, 18}, Kind::Break, 16, false}, {{20, player.duration}, Kind::Outro, 20, true}});
            segments->setProperty("autoBreak", true);
            if (!until("an uncertain intro only gets a button", [&] {
                return player.position > 2 && player.position < 4 && segments->active() == 1 && segments->ranges().size() == 5;
            })) return false;
            player.seek(7.5);
            bool played = false;
            if (!until("each break is skipped on its own", [&] {
                played = played || (player.position > 8.7 && player.position < 9.9) || (player.position > 12.7 && player.position < 13.9);
                return player.position > 14.1 && player.position < 16 && feedbackMessage->property("text") == "Break skipped";
            })) return false;
            if (played) { qCritical("FAIL a break played with automatic skipping on"); return false; }
            if (!until("an uncertain break only gets a button", [&] {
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
            segments->assume(intro, {{{10, 11}, Kind::Break, 10, true, true, true}});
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
            segments->assume(intro, detected);
        }
