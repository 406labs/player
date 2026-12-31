        {
            // A second subtitle track shows at the top, keeps its own timing fixes and comes back by language.
            auto *tools = root.findChild<QObject *>("tools");
            auto *popup = tools ? tools->property("contentItem").value<QQuickItem *>() : nullptr;
            auto *second = qobject_cast<SecondSubtitles *>(qmlContext(&root)->contextProperty("secondSubtitles").value<QObject *>());
            auto *mainSync = qobject_cast<SubtitleSync *>(qmlContext(&root)->contextProperty("subtitleSync").value<QObject *>());
            if (!tools || !popup || !second || !mainSync) return false;
            QSettings settings;
            const auto mainChoice = settings.value("trackChoices/subtitles"), audioChoice = settings.value("trackChoices/audio");
            const QDir dual(QFileInfo(originalFile).dir().filePath("Dual"));
            const auto episode = [&](int number) { return dual.filePath(QString("Episodes/Episode %1.mkv").arg(number)); };
            // Repeater delegates belong to the visual tree, not the popup's QObject tree.
            const auto menuRow = [&](const QString &name) -> QQuickItem * {
                auto pending = popup->childItems();
                while (!pending.isEmpty()) {
                    auto *child = pending.takeLast();
                    if (child->objectName() == name) return child;
                    pending.append(child->childItems());
                }
                return nullptr;
            };
            const auto visibleRows = [&] {
                QStringList names;
                auto pending = popup->childItems();
                while (!pending.isEmpty()) {
                    auto *child = pending.takeFirst();
                    if (!child->isVisible()) continue;
                    if (child->inherits("QQuickItemDelegate")) names << child->property("text").toString();
                    pending.append(child->childItems());
                }
                return names;
            };
            const auto closeTools = [&] {
                QMetaObject::invokeMethod(tools, "close");
                return until("the subtitle menu closes", [&] { return !tools->property("visible").toBool(); });
            };
            const auto trackId = [&](const QString &language) {
                for (const auto &entry : std::as_const(player.subtitleTracks))
                    if (entry.toMap()["lang"].toString() == language) return entry.toMap()["trackId"].toInt();
                return 0;
            };
            const auto mpvTrack = [&](const char *property) {
                char *value = mpv_get_property_string(player.handle(), property);
                const QString text = value ? QString::fromUtf8(value) : QString();
                mpv_free(value);
                return text;
            };
            const auto mpvNumber = [&](const char *property) {
                double value = -1;
                mpv_get_property(player.handle(), property, MPV_FORMAT_DOUBLE, &value);
                return value;
            };
            // Subtitle glyphs are white. The test video has none.
            const auto whiteRows = [&](double from, double to) {
                const auto im = capture();
                const auto area = video->mapRectToScene(video->boundingRect());
                int count = 0;
                for (int y = int(area.top() + area.height() * from); y < int(area.top() + area.height() * to); ++y)
                    for (int x = int(area.left()); x < int(area.right()); x += 2) {
                        const auto pixel = im.pixelColor(x, y);
                        if (pixel.red() > 220 && pixel.green() > 220 && pixel.blue() > 220) ++count;
                    }
                return count;
            };

            // A file with one subtitle track shows exactly the menu it always has.
            player.open(episode(3));
            if (!until("a file with one subtitle track opens", [&] {
                return player.loaded && player.mediaPath() == episode(3) && player.subtitleTracks.size() == 1;
            })) return false;
            click(item("ccButton"), .5);
            if (!until("with one track the subtitle menu has no second subtitle", [&] {
                auto *row = menuRow("secondSubtitle");
                const auto rows = visibleRows();
                return tools->property("visible").toBool() && row && !row->isVisible() && !rows.isEmpty()
                    && rows.first() == "Subtitles off" && !rows.join('\n').contains("Second");
            })) return false;
            if (!closeTools()) return false;
            if (!until("with the second subtitle off, sync shows the main track and nothing new is saved", [&] {
                return player.secondSubtitleId() == 0 && mpvTrack("secondary-sid") == "no" && mainSync->hasTrack()
                    && second->fixStateValue() == 0 && PlaybackStore().load(episode(3)).secondSubtitleKey.isEmpty();
            })) return false;

            // English stays at the bottom and Spanish joins it at the top.
            player.open(episode(1));
            if (!until("a file with English and Spanish subtitles opens with one of them", [&] {
                return player.loaded && player.mediaPath() == episode(1) && player.subtitleTracks.size() == 2
                    && player.secondSubtitleId() == 0 && player.position > .3;
            })) return false;
            if (!player.paused) player.togglePause();
            player.chooseTrack(false, trackId("eng"));
            click(item("ccButton"), .5);
            if (!until("the subtitle menu offers a second subtitle, Off", [&] {
                auto *row = menuRow("secondSubtitle");
                return tools->property("visible").toBool() && row && row->isVisible()
                    && row->property("text").toString().startsWith("Second subtitle: Off");
            })) return false;
            click(menuRow("secondSubtitle"), .5);
            const QString spanishRow = "second" + QString::number(trackId("spa"));
            const QString englishRow = "second" + QString::number(trackId("eng"));
            if (!until("the second subtitle page lists every track except the main one", [&] {
                auto *off = menuRow("secondOff"), *spanish = menuRow(spanishRow), *english = menuRow(englishRow);
                return off && off->isVisible() && off->property("highlighted").toBool() && spanish && spanish->isVisible()
                    && english && !english->isVisible();
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".second-subtitle-menu.png");
            click(menuRow(spanishRow), .5);
            const auto spanishLabel = player.subtitleTracks.at(1).toMap()["label"].toString();
            if (!until("choosing Spanish names it in a notice", [&] { return card("cc", "Second subtitle · " + spanishLabel); })) {
                qCritical() << "The notice shows" << feedback->isVisible() << feedback->property("symbol") << feedbackMessage->property("text");
                return false;
            }
            if (!until("choosing Spanish shows it at the top with English at the bottom", [&] {
                return !tools->property("visible").toBool() && player.secondSubtitleId() == trackId("spa")
                    && mpvTrack("secondary-sid") != "no" && mpvTrack("sid").toInt() == trackId("eng")
                    && whiteRows(0, .3) > 30 && whiteRows(.7, 1) > 30;
            })) {
                qCritical() << "Tracks" << tools->property("visible") << player.secondSubtitleId() << mpvTrack("secondary-sid") << mpvTrack("sid")
                            << trackId("spa") << trackId("eng") << "white" << whiteRows(0, .3) << whiteRows(.7, 1);
                return false;
            }
            if (!output.isEmpty()) capture().save(output + ".two-subtitles.png");
            if (!until("the main track and the subtitle menu are unchanged by the second one", [&] {
                return player.subtitleTracks.at(0).toMap()["selected"].toBool() && !player.subtitleTracks.at(1).toMap()["selected"].toBool()
                    && player.subtitleTracks.at(1).toMap()["secondary"].toBool()
                    && PlaybackStore().load(episode(1)).secondSubtitleKey == player.subtitleTracks.at(1).toMap()["key"].toString();
            })) return false;
            // Whether a row of the picture has subtitle text. Small text in picture in picture is antialiased, so every
            // pixel counts and near-white is enough: none of the test pictures' colours is light in all three channels.
            const auto textRow = [](const QImage &im, const QRectF &area, int y) {
                int light = 0;
                for (int x = int(area.left()); x < int(area.right()); ++x) {
                    const auto pixel = im.pixelColor(x, y);
                    if (pixel.red() > 180 && pixel.green() > 180 && pixel.blue() > 180 && ++light >= 2) return true;
                }
                return false;
            };
            // The Spanish cue has two rows. Its first row is what has to stay clear of the edge and of the controls.
            const auto firstRow = [&] {
                const auto im = capture();
                const auto area = video->mapRectToScene(video->boundingRect());
                for (int y = int(area.top()); y < int(area.top() + area.height() / 2); ++y)
                    if (textRow(im, area, y)) return double(y);
                return -1.;
            };
            // The last row of the main line, in the lower half.
            const auto lastRow = [&] {
                const auto im = capture();
                const auto area = video->mapRectToScene(video->boundingRect());
                for (int y = int(area.bottom()) - 1; y > int(area.top() + area.height() / 2); --y)
                    if (textRow(im, area, y)) return double(y);
                return -1.;
            };
            // The top line's first row is about as far from the top as the main line is from the bottom, 4.6% in mpv. mpv
            // draws the top line on the picture and the main line on the whole view, so bars above and below the picture
            // count for a little.
            const auto balanced = [&] {
                const auto area = video->mapRectToScene(video->boundingRect());
                const double top = (firstRow() - area.top()) / area.height(), bottom = (area.bottom() - 1 - lastRow()) / area.height();
                return firstRow() >= 0 && lastRow() >= 0 && top > .03 && top < .09 && std::abs(top - bottom) < .025;
            };
            // How tall the top line's first row is, so a change of size is seen on screen, not just in the settings.
            const auto topHeight = [&] {
                const auto im = capture();
                const auto area = video->mapRectToScene(video->boundingRect());
                const int top = int(firstRow());
                if (top < 0) return 0;
                int y = top;
                while (y < int(area.top() + area.height() / 2) && textRow(im, area, y)) ++y;
                return y - top;
            };
            const auto gaps = [&] {
                const auto area = video->mapRectToScene(video->boundingRect());
                return QString("first row %1, last row %2, view %3 to %4").arg(firstRow()).arg(lastRow()).arg(area.top()).arg(area.bottom());
            };
            const auto showControls = [&](bool shown) { root.setProperty("controlsIdle", !shown); };
            // The first row stays put while the controls slide in, and only the main line rises above them.
            const auto stillWithControls = [&](const char *name) {
                showControls(false);
                double hidden = -1;
                if (!until("the controls hide", [&] {
                    hidden = firstRow();
                    return rail->property("reveal").toDouble() == 0 && hidden >= 0;
                })) return false;
                showControls(true);
                if (!until(name, [&] { return rail->property("reveal").toDouble() == 1 && std::abs(firstRow() - hidden) <= 1; })) {
                    qCritical() << "First row" << firstRow() << "with the controls, and" << hidden << "without";
                    if (!output.isEmpty()) capture().save(output + ".controls-moved.png");
                    return false;
                }
                showControls(false);
                return true;
            };
            if (!until("the top line's first row is as far from the top as the main line is from the bottom", balanced)) {
                qCritical() << gaps() << mpvTrack("secondary-sid") << video->width() << video->height();
                return false;
            }
            {
                // The top line's box takes the viewer's background opacity, as the main line's does. Across the first row,
                // between its outermost letters, the red picture shows through a faint box and hardly through a dark one.
                const auto boxRed = [&] {
                    const auto im = capture();
                    const auto area = video->mapRectToScene(video->boundingRect());
                    const int top = int(firstRow()), rows = topHeight();
                    int left = int(area.right()), right = int(area.left());
                    for (int y = top; y < top + rows; ++y)
                        for (int x = int(area.left()); x < int(area.right()); ++x) {
                            const auto pixel = im.pixelColor(x, y);
                            if (pixel.red() > 220 && pixel.green() > 220 && pixel.blue() > 220) { left = qMin(left, x); right = qMax(right, x); }
                        }
                    // The share of the pixels that aren't letters where the picture's red shows clearly.
                    int red = 0, count = 0;
                    for (int y = top; y < top + rows; ++y)
                        for (int x = left; x <= right; ++x) {
                            const auto pixel = im.pixelColor(x, y);
                            if (pixel.green() > 150) continue;
                            ++count;
                            if (pixel.red() > 150) ++red;
                        }
                    return count ? double(red) / count : -1.;
                };
                const double background = qualityPrefs->property("subtitleBackground").toDouble();
                qualityPrefs->setProperty("subtitleBackground", .1);
                double faint = -1;
                if (!until("a faint background lets the picture show behind the top line", [&] { faint = boxRed(); return faint > .4; })) {
                    qCritical() << "Share of red behind the top line" << faint;
                    return false;
                }
                qualityPrefs->setProperty("subtitleBackground", .9);
                double dark = -1;
                if (!until("a dark background hides the picture behind the top line", [&] { dark = boxRed(); return dark >= 0 && dark < .05; })) {
                    qCritical() << "Share of red behind the top line" << dark << "after" << faint;
                    return false;
                }
                if (!output.isEmpty()) capture().save(output + ".top-background.png");
                qualityPrefs->setProperty("subtitleBackground", background);
            }
            QMetaObject::invokeMethod(&root, "toggleCompact");
            if (!until("in picture in picture the controls hide", [&] { return root.property("compact").toBool(); })) return false;
            showControls(false);
            if (!until("in picture in picture both lines keep the same gap from their edges", balanced)) {
                qCritical() << gaps() << mpvTrack("secondary-sid") << video->width() << video->height();
                return false;
            }
            if (!stillWithControls("in picture in picture the controls leave the top line where it is")) return false;
            if (!output.isEmpty()) capture().save(output + ".two-subtitles-pip.png");
            // The largest text, still with two rows.
            const double size = qualityPrefs->property("subtitleSize").toDouble();
            const int smaller = topHeight();
            qualityPrefs->setProperty("subtitleSize", 80);
            if (!until("the top line grows with the subtitle size", [&] { return smaller > 0 && topHeight() > smaller * 1.6; })) {
                qCritical() << "Row height" << topHeight() << "after" << smaller;
                return false;
            }
            if (!until("large text keeps the same gap from both edges in picture in picture", balanced)) {
                qCritical() << gaps() << mpvTrack("secondary-sid") << video->width() << video->height();
                return false;
            }
            if (!stillWithControls("the controls leave large text where it is")) return false;
            if (!output.isEmpty()) capture().save(output + ".two-subtitles-large.png");
            qualityPrefs->setProperty("subtitleSize", size);
            QMetaObject::invokeMethod(&root, "toggleCompact");
            // Later checks start with the controls as a window shows them.
            showControls(true);
            if (!until("back from picture in picture with both lines in place", [&] {
                return !root.property("compact").toBool() && balanced() && whiteRows(0, .3) > 30 && whiteRows(.7, 1) > 30;
            })) {
                qCritical() << gaps() << mpvTrack("secondary-sid") << video->width() << video->height();
                return false;
            }
            // Choosing the second track as the main one turns the second subtitle off.
            player.chooseTrack(false, trackId("spa"));
            if (!until("the main track can't also be the second one", [&] {
                return player.secondSubtitleId() == 0 && mpvTrack("secondary-sid") == "no" && mpvTrack("sid").toInt() == trackId("spa");
            })) return false;
            player.chooseTrack(false, trackId("eng"));
            player.chooseSecondTrack(trackId("spa"));
            if (!until("Spanish is the second subtitle again", [&] { return player.secondSubtitleId() == trackId("spa"); })) return false;

            // The next episode picks Spanish again, and one without Spanish starts with it off.
            player.stepEpisode(1);
            if (!until("the next episode opens with Spanish as the second subtitle", [&] {
                return player.loaded && player.mediaPath() == episode(2) && player.secondSubtitleId() == trackId("spa")
                    && player.secondSubtitleId() > 0 && mpvTrack("secondary-sid") != "no"
                    && mpvTrack("sid").toInt() == trackId("eng");
            })) return false;
            // Its Spanish cue has one row, and keeps the same margin as two rows do.
            if (!until("a one-row top line keeps the same gap from the top", balanced)) {
                qCritical() << gaps() << mpvTrack("secondary-sid") << video->width() << video->height();
                return false;
            }
            player.stepEpisode(1);
            if (!until("an episode without Spanish opens with the second subtitle off", [&] {
                return player.loaded && player.mediaPath() == episode(3) && player.secondSubtitleId() == 0
                    && mpvTrack("secondary-sid") == "no" && settings.value("trackChoices/secondSubtitles").toMap().value("language").toString() == "es";
            })) return false;
            // Subtitles off here, with no second subtitle to turn off, still keeps the next episode from showing one alone.
            player.chooseTrack(false, 0);
            if (!until("Subtitles off forgets the second language too", [&] {
                return mpvTrack("sid") == "no" && !settings.contains("trackChoices/secondSubtitles");
            })) return false;
            player.open(episode(2));
            if (!until("after Subtitles off, an episode with Spanish opens without a second subtitle", [&] {
                return player.loaded && player.mediaPath() == episode(2) && player.position > .3
                    && player.secondSubtitleId() == 0 && mpvTrack("secondary-sid") == "no";
            })) return false;
            player.open(episode(1));
            if (!until("the first episode remembers its own second subtitle", [&] {
                return player.loaded && player.mediaPath() == episode(1) && player.secondSubtitleId() == trackId("spa");
            })) return false;

            // Subtitles off in the menu turns off both lines, also when the file opens again.
            click(item("ccButton"), .5);
            if (!until("the subtitle menu offers Subtitles off", [&] {
                auto *off = menuRow("subtitlesOff");
                return tools->property("visible").toBool() && off && off->isVisible();
            })) return false;
            click(menuRow("subtitlesOff"), .5);
            if (!until("Subtitles off hides the top line too", [&] {
                return !tools->property("visible").toBool() && mpvTrack("sid") == "no" && mpvTrack("secondary-sid") == "no"
                    && player.secondSubtitleId() == 0 && PlaybackStore().load(episode(1)).secondSubtitleKey == "off"
                    && !settings.contains("trackChoices/secondSubtitles") && whiteRows(.7, 1) == 0;
            })) return false;
            player.open(episode(3));
            if (!until("another episode opens", [&] { return player.loaded && player.mediaPath() == episode(3); })) return false;
            player.open(episode(1));
            if (!until("with subtitles off, the file opens with neither line", [&] {
                return player.loaded && player.mediaPath() == episode(1) && player.position > .3 && mpvTrack("sid") == "no"
                    && mpvTrack("secondary-sid") == "no" && player.secondSubtitleId() == 0;
            })) return false;

            {
                // A short cue, then one that nearly fills a row at size 80 in a 1280×720 picture: the first row of both
                // starts at the same place, whether the second wraps or not with the fonts here.
                const auto wrap = dual.filePath("Wrap/Wait.mkv");
                const auto normal = window.size();
                const double size = qualityPrefs->property("subtitleSize").toDouble();
                player.open(wrap);
                if (!until("the file with a short and a long cue opens", [&] {
                    return player.loaded && player.mediaPath() == wrap && trackId("spa") > 0 && player.position > .2;
                })) return false;
                if (!player.paused) player.togglePause();
                player.chooseTrack(false, trackId("eng"));
                player.chooseSecondTrack(trackId("spa"));
                player.seek(2);
                int smaller = 0;
                // From its copy, which places the first row, rather than from the track as it is.
                if (!until("the short cue shows from its copy at the usual size", [&] {
                    smaller = topHeight();
                    return mpvTrack("secondary-sub-text") == "Wait for me." && smaller > 0 && mpvTrack("secondary-sid") != "no"
                        && mpvTrack("secondary-sid").toInt() != trackId("spa");
                })) return false;
                qualityPrefs->setProperty("subtitleSize", 80);
                window.resize(1280, 720 + int(rail->height()));
                if (!until("the short cue grows to size 80 in a 1280×720 picture", [&] {
                    return std::abs(video->width() - 1280) < 1 && std::abs(video->height() - 720) < 1 && topHeight() > smaller * 1.6;
                })) {
                    qCritical() << "Row height" << topHeight() << "after" << smaller << video->width() << video->height();
                    return false;
                }
                double first = -1;
                if (!until("the short cue shows at size 80 in a 1280×720 picture", [&] {
                    first = firstRow();
                    return std::abs(video->width() - 1280) < 1 && std::abs(video->height() - 720) < 1 && player.secondSubtitleId() == trackId("spa")
                        && mpvTrack("secondary-sub-text") == "Wait for me." && balanced();
                })) {
                    qCritical() << gaps() << video->width() << video->height() << mpvTrack("secondary-sub-text");
                    return false;
                }
                if (!output.isEmpty()) capture().save(output + ".wrap-short.png");
                player.seek(8);
                if (!until("the long cue starts its first row where the short one did", [&] {
                    return mpvTrack("secondary-sub-text") == "Will you still be here when I come back?" && std::abs(firstRow() - first) <= 1;
                })) {
                    qCritical() << "First row" << firstRow() << "after" << first;
                    return false;
                }
                if (!output.isEmpty()) capture().save(output + ".wrap-long.png");
                qualityPrefs->setProperty("subtitleSize", size);
                window.resize(normal);
                player.chooseSecondTrack(0);
            }
            {
                // A wide film has bars above and below the picture taller than the gap. The top line still keeps its gap
                // from the top of the view, inside the bar, as the main line does from the bottom.
                const auto wide = dual.filePath("Wide/Film.mkv");
                player.open(wide);
                if (!until("the wide film opens", [&] {
                    return player.loaded && player.mediaPath() == wide && trackId("spa") > 0 && player.position > .2;
                })) return false;
                if (!player.paused) player.togglePause();
                player.chooseTrack(false, trackId("eng"));
                player.chooseSecondTrack(trackId("spa"));
                if (!until("in a wide film the top line keeps its gap from the top of the view, in the bar", [&] {
                    const auto area = video->mapRectToScene(video->boundingRect());
                    const double bar = (area.height() - area.width() / 2.39) / 2;
                    return player.secondSubtitleId() == trackId("spa") && mpvTrack("secondary-sid") != "no"
                        && mpvTrack("secondary-sid").toInt() != trackId("spa") && bar > 40 && balanced() && firstRow() - area.top() < bar;
                })) {
                    qCritical() << gaps();
                    return false;
                }
                if (!output.isEmpty()) capture().save(output + ".wide-film.png");
                // Opening a side panel shrinks the main line's text with the picture, and the top line's with it.
                const auto widths = [&] {
                    const auto im = capture();
                    const auto area = video->mapRectToScene(video->boundingRect());
                    const auto span = [&](int from, int step) {
                        int left = int(area.right()), right = int(area.left()), y = from;
                        for (; y > int(area.top()) && y < int(area.bottom()) && textRow(im, area, y); y += step)
                            for (int x = int(area.left()); x < int(area.right()); ++x) {
                                const auto pixel = im.pixelColor(x, y);
                                if (pixel.red() > 180 && pixel.green() > 180 && pixel.blue() > 180) { left = qMin(left, x); right = qMax(right, x); }
                            }
                        return right > left ? double(right - left) : 0.;
                    };
                    return std::pair{span(int(firstRow()), 1), span(int(lastRow()), -1)};
                };
                const auto [topBefore, bottomBefore] = widths();
                root.setProperty("showEpisodes", true);
                if (!until("with the episodes open, the top line shrinks as much as the main one", [&] {
                    const auto [top, bottom] = widths();
                    return topBefore > 0 && bottomBefore > 0 && top > 0 && bottom > 0 && bottom < bottomBefore * .97
                        && std::abs(top / topBefore - bottom / bottomBefore) < .04;
                })) {
                    const auto [top, bottom] = widths();
                    qCritical() << "Top" << topBefore << "to" << top << "and bottom" << bottomBefore << "to" << bottom;
                    return false;
                }
                if (!output.isEmpty()) capture().save(output + ".wide-film-episodes.png");
                root.setProperty("showEpisodes", false);
                if (!until("with the episodes closed, both lines are back to their size", [&] {
                    const auto [top, bottom] = widths();
                    return std::abs(top - topBefore) <= 2 && std::abs(bottom - bottomBefore) <= 2;
                })) return false;
                player.chooseSecondTrack(0);
            }

            // A second track from another release, 2 s late, is offered its own fix.
            const auto late = dual.filePath("Late/Show.mkv");
            player.open(late);
            if (!until("the late release opens with English and the Spanish sidecar", [&] {
                return player.loaded && player.mediaPath() == late && trackId("eng") > 0 && trackId("es") > 0;
            })) return false;
            player.chooseTrack(false, trackId("eng"));
            player.chooseSecondTrack(trackId("es"));
            auto *fix = item("fixSecondSubtitles");
            auto *dismiss = item("dismissSecondSubtitleFix");
            auto *mainFix = item("fixSubtitles");
            if (!fix || !dismiss || !mainFix) return false;
            if (!until("the late second track is offered its own fix", [&] {
                return player.secondSubtitleId() == trackId("es") && second->fixStateValue() == 1 && fix->isVisible() && dismiss->isVisible()
                    && fix->property("text") == "Fix Top Subtitles" && second->fixSummary().startsWith("These subtitles")
                    && !mainFix->isVisible() && mainSync->fixStateValue() == 0;
            }, nullptr, 60000)) return false;
            if (!output.isEmpty()) capture().save(output + ".fix-top-subtitles.png");
            // A check or an offer belongs to the audio it was made for.
            if (player.audioTracks.size() != 2) return false;
            const int speech = player.audioTracks.at(0).toMap()["trackId"].toInt(), silent = player.audioTracks.at(1).toMap()["trackId"].toInt();
            player.chooseTrack(true, silent);
            if (!until("another audio track withdraws the offer made for the first one", [&] {
                return second->fixStateValue() == 0 && !fix->isVisible();
            })) return false;
            player.chooseTrack(true, speech);
            if (!second->checking()) { qCritical("FAIL back on the speech the top line is checked again"); return false; }
            qInfo("PASS back on the speech the top line is checked again");
            player.chooseTrack(true, silent);
            QElapsedTimer settled;
            settled.start();
            if (!until("a check stopped by another audio track offers nothing for it", [&] {
                return !second->checking() && settled.elapsed() > 4000 && second->fixStateValue() == 0;
            }, nullptr, 60000)) return false;
            player.chooseTrack(true, speech);
            if (!until("on the speech again, the fix is offered again", [&] {
                return second->fixStateValue() == 1 && fix->isVisible();
            }, nullptr, 60000)) return false;
            const auto englishKey = player.subtitleTracks.at(0).toMap()["key"].toString();
            const auto originalSecond = mpvTrack("secondary-sid");
            const auto sidecarKey = player.subtitleTracks.at(1).toMap()["key"].toString();
            const auto unfixed = [&] {
                const auto saved = PlaybackStore().load(late).subtitleTiming(sidecarKey);
                return saved.offset == 0 && saved.rate == 1 && saved.shifts.isEmpty() && second->timing().offset == 0;
            };
            // A fix stopped while its copy is prepared changes nothing: by the × still showing, or by another audio offset.
            const auto stoppedFix = [&](const char *name) {
                QElapsedTimer since;
                since.start();
                return until(name, [&] {
                    // A new offset can bring a new offer, found for it, but never the old fix.
                    return since.elapsed() > 3000 && second->fixStateValue() != 2 && unfixed()
                        && mpvTrack("secondary-sid") == originalSecond;
                });
            };
            click(fix, .5);
            click(dismiss, .5);
            if (!stoppedFix("dismissing a fix while it is prepared leaves the top line and the saved timing alone")
                || second->fixStateValue() != 0 || fix->isVisible()) return false;
            settings.remove("subtitles/fixDismissed/" + QCryptographicHash::hash((late + '\n' + sidecarKey).toUtf8(),
                                                                                 QCryptographicHash::Sha256).toHex());
            player.chooseTrack(true, silent);
            player.chooseTrack(true, speech);
            if (!until("offered again once no longer dismissed", [&] { return second->fixStateValue() == 1 && fix->isVisible(); }, nullptr, 60000))
                return false;
            click(fix, .5);
            player.setDelay(true, .3);
            if (!stoppedFix("another audio offset while a fix is prepared leaves the top line and the saved timing alone")) return false;
            player.setDelay(true, 0);
            if (!until("back at the first offset, the fix is offered again", [&] {
                return second->fixStateValue() == 1 && fix->isVisible() && std::abs(player.audioDelay) < .001;
            }, nullptr, 60000)) return false;
            // Turning the second subtitle off while a fix applies keeps it off, and no copy is left in mpv's list.
            const auto listed = [&] {
                int64_t count = -1;
                mpv_get_property(player.handle(), "track-list/count", MPV_FORMAT_INT64, &count);
                return count;
            };
            // Every track mpv lists is one the menus show, so no copy of the top line is left: a picture, the audio and the subtitles.
            const auto withoutCopies = [&] { return int64_t(1 + player.audioTracks.size() + player.subtitleTracks.size()); };
            click(fix, .5);
            player.chooseSecondTrack(0);
            {
                QElapsedTimer since;
                since.start();
                if (!until("turning the second subtitle off while a fix applies keeps it off and leaves no copy", [&] {
                    return since.elapsed() > 3000 && mpvTrack("secondary-sid") == "no" && listed() == withoutCopies() && unfixed()
                        && PlaybackStore().load(late).secondSubtitleKey == "off" && second->fixStateValue() == 0;
                })) return false;
            }
            player.chooseSecondTrack(trackId("es"));
            if (!until("the sidecar is the second subtitle again, with its fix on offer", [&] {
                // Shown from its copy, so the fix below is the only thing that changes the track.
                return player.secondSubtitleId() == trackId("es") && second->fixStateValue() == 1 && fix->isVisible()
                    && mpvTrack("secondary-sid") != "no" && mpvTrack("secondary-sid").toInt() != trackId("es");
            }, nullptr, 60000)) return false;
            const auto copyShown = mpvTrack("secondary-sid");
            click(fix, .5);
            // The copy is written and added without making the window wait for mpv, and the fix
            // is saved and announced only once mpv shows it.
            {
                const auto saved = PlaybackStore().load(late).subtitleTiming(sidecarKey);
                if (mpvTrack("secondary-sid") != copyShown || second->fixStateValue() != 1 || saved.offset != 0 || saved.rate != 1) {
                    qCritical("FAIL applying a fix waits for mpv to show it before saving it, not while the click is handled");
                    return false;
                }
            }
            qInfo("PASS applying a fix waits for mpv to show it before saving it, not while the click is handled");
            if (!until("fixing the top line moves only the second track", [&] {
                const auto record = PlaybackStore().load(late);
                const auto saved = record.subtitleTiming(record.secondSubtitleKey);
                const auto main = record.subtitleTiming(englishKey);
                return second->fixStateValue() == 2 && fix->property("text") == "Undo Fix" && !dismiss->isVisible()
                    && std::abs(second->timing().videoTime(180, 180) - 178) < .3 && std::abs(saved.offset - second->timing().offset) < 1e-9
                    && main.offset == 0 && main.rate == 1 && main.shifts.isEmpty()
                    && player.timing().offset == 0 && player.subtitleDelay == 0 && mpvNumber("sub-delay") == 0
                    && player.secondSubtitleId() == trackId("es") && mpvTrack("secondary-sid").toInt() != trackId("es");
            })) return false;
            click(fix, .5);
            // Undo keeps the fix saved and offered until mpv shows the original track again.
            if (unfixed() || second->fixStateValue() != 2) {
                qCritical("FAIL Undo waits for mpv to show the original track before saving");
                return false;
            }
            qInfo("PASS Undo waits for mpv to show the original track before saving");
            if (!until("Undo restores the second track's timing and stops the offer", [&] {
                const auto record = PlaybackStore().load(late);
                return second->fixStateValue() == 0 && !fix->isVisible() && second->timing().offset == 0
                    && record.subtitleTiming(record.secondSubtitleKey).offset == 0
                    && mpvTrack("secondary-sid") != "no" && player.secondSubtitleId() == trackId("es");
            })) return false;
            {
                // The top line keeps its own timing while the main track plays at another speed, which mpv applies to both lines.
                QFile sidecar(dual.filePath("Late/Show.es.srt"));
                if (!sidecar.open(QIODevice::ReadOnly)) return false;
                const auto lines = SubtitleTiming::parseSrt(sidecar.readAll());
                // The test video has a frame a second, so pick a line around a whole second.
                SubtitleCue line{0, 0, {}};
                double at = 0;
                for (qsizetype i = 20; i < lines.size() && line.text.isEmpty(); ++i) {
                    const auto &candidate = lines.at(i);
                    const double from = second->timing().videoTime(candidate.start, candidate.start);
                    const double to = second->timing().videoTime(candidate.end, candidate.start);
                    at = std::ceil(from + .4);
                    if (at < to - .4) line = candidate;
                }
                if (line.text.isEmpty()) return false;
                if (!player.paused) player.togglePause();
                // Speed changes in quick succession replace copies while mpv is still adding or selecting earlier ones.
                for (int i = 0; i < 24; ++i) {
                    mpv_set_property_string(player.handle(), "sub-speed", i % 2 ? "1" : "1.25");
                    QElapsedTimer step;
                    step.start();
                    while (step.elapsed() < 20 + 15 * (i % 4)) processSmokeEvents();
                    if (player.secondSubtitleId() != trackId("es")) {
                        qCritical("FAIL quick speed changes never leave the top line without its track");
                        return false;
                    }
                }
                qInfo("PASS quick speed changes never leave the top line without its track");
                for (const char *speed : {"1.25", "1"}) {
                    mpv_set_property_string(player.handle(), "sub-speed", speed);
                    player.seek(at);
                    const QString name = QString("at main subtitle speed %1 the top line keeps its own timing").arg(speed);
                    if (!until(name.toUtf8().constData(), [&] {
                        return std::abs(player.position - at) < .2 && mpvTrack("secondary-sub-text") == line.text.trimmed();
                    })) return false;
                }
            }
            // With fixes applied automatically, the second track is fixed on its own too.
            const auto secondKey = PlaybackStore().load(late).secondSubtitleKey;
            settings.remove("subtitles/fixDismissed/" + QCryptographicHash::hash((late + '\n' + secondKey).toUtf8(),
                                                                                 QCryptographicHash::Sha256).toHex());
            mainSync->setAutoFix(true);
            player.open(episode(3));
            if (!until("another file opens before the late release again", [&] { return player.loaded && player.mediaPath() == episode(3); })) return false;
            player.open(late);
            if (!until("automatic fixes move the top line on their own and still offer Undo", [&] {
                return player.loaded && player.mediaPath() == late && player.secondSubtitleId() == trackId("es")
                    && second->fixStateValue() == 2 && fix->isVisible() && std::abs(second->timing().videoTime(180, 180) - 178) < .3
                    && player.timing().offset == 0 && mainSync->fixStateValue() == 0;
            }, nullptr, 60000)) return false;
            mainSync->setAutoFix(false);
            player.chooseSecondTrack(0);
            if (!until("the second subtitle turns off", [&] {
                return player.secondSubtitleId() == 0 && mpvTrack("secondary-sid") == "no"
                    && PlaybackStore().load(late).secondSubtitleKey == "off" && !settings.contains("trackChoices/secondSubtitles");
            })) return false;
            // Later checks expect playback, as a newly opened file has.
            if (player.paused) player.togglePause();
            if (audioChoice.isValid()) settings.setValue("trackChoices/audio", audioChoice);
            else settings.remove("trackChoices/audio");
            if (mainChoice.isValid()) settings.setValue("trackChoices/subtitles", mainChoice);
            else settings.remove("trackChoices/subtitles");
        }
