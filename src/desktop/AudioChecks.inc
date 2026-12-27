        {
            if (!until("untagged audio shows Horizon with the filename and fallback record", [&] {
                auto *scene = item("audioVisualizer");
                return scene && scene->isVisible() && scene->property("style") == "horizon" &&
                    scene->property("running").toBool() && item("audioTitle")->property("text") == "Audio only" &&
                    !item("audioCover")->isVisible() && capture().pixelColor(400, 160).red() > 200;
            })) return false;
            player.open(QFileInfo(originalFile).dir().filePath("Music/Prelude.m4a"));
            if (!until("first track in a shared music folder", [&] {
                return player.loaded && !player.hasVideo && player.title == "Prelude.m4a";
            })) return false;
            if (!finish() || !until("audio prompt skips the intervening video", [&] {
                return player.nextFile == "Tagged.mp3" && prompt->property("opened").toBool() &&
                    remember->property("text") == "Remember for audio" && !remember->property("checked").toBool();
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".audio-prompt.png");
            click(remember, .25);
            keyPress(Qt::Key_Return);
            if (!until("remembering Load next applies to audio alone", [&] {
                return player.loaded && player.title == "Tagged.mp3" && player.audioPolicy() == "always" &&
                    player.videoPolicy() == "ask" && QSettings().value("audioCompletion") == "always";
            })) return false;
            player.open(QFileInfo(originalFile).dir().filePath("Music/Prelude.m4a"));
            if (!until("reopen the first track for autoplay", [&] {
                return player.loaded && player.title == "Prelude.m4a" && player.position > .1;
            }) || !finish() || !until("audio autoplay skips video and advances without prompting", [&] {
                return player.loaded && player.title == "Tagged.mp3" && player.nextFile.isEmpty() && !player.paused;
            })) return false;
            if (!until("MP3 cover art stays audio-only and the source drives the visualizer", [&] {
                auto *scene = item("audioVisualizer");
                return player.loaded && !player.hasVideo && scene && scene->property("level").toFloat() > .1f &&
                    item("audioCover")->isVisible() && item("audioTitle")->property("text") == "Daybreak" &&
                    player.property("audioArtist") == "Elia West";
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".horizon.png");
            const int originalVolume = player.volume();
            const double beforeMute = player.position;
            player.setVolume(0);
            if (!until("muting does not stop source analysis", [&] {
                return !player.volume() && player.position > beforeMute + .15 &&
                    item("audioVisualizer")->property("level").toFloat() > .1f;
            })) return false;
            player.setVolume(originalVolume);
            click(item("play"), .5);
            if (!until("pausing stops visualization and keeps the playback controls", [&] {
                return player.paused && !item("audioVisualizer")->property("running").toBool() &&
                    item("audioPresentation")->property("stateLabel") == "Paused" && rail->isVisible();
            })) return false;
            const auto choosePreset = [&](const char *name) {
                const bool paused = player.paused;
                rightClickViewport();
                if (!until("right-clicking media with audio offers Equalizer", [&] {
                    auto *command = item("menuEqualizer");
                    return menu->property("opened").toBool() && command && command->isVisible() && command->isEnabled();
                })) return false;
                openSubmenu(item("menuEqualizer"));
                const auto presetRow = [&](const char *key) {
                    return visualChild(content, (QByteArray("menuPreset_") + key).constData());
                };
                if (!until("the submenu explains all five presets and marks the current sound inside Player", [&] {
                    QSet<QString> explanations;
                    for (const char *key : {"flat", "bass", "vocal", "night", "custom"}) {
                        auto *row = presetRow(key);
                        if (!row || !row->isVisible() || !root.boundingRect().contains(row->mapRectToScene(row->boundingRect())) ||
                            row->property("checked").toBool() != (QSettings().value("playbackSettings/equalizer", "flat") == key)) return false;
                        auto *detail = visualChild(row, "presetDescription");
                        if (!detail || !detail->isVisible() || detail->property("truncated").toBool() ||
                            !row->boundingRect().contains(detail->mapRectToItem(row, detail->boundingRect()))) return false;
                        explanations.insert(detail->property("text").toString());
                    }
                    return explanations.size() == 5 && !explanations.contains(QString());
                })) return false;
                auto *preset = presetRow(name);
                if (paused && QByteArray(name) == "bass") {
                    auto *night = presetRow("night");
                    pointer(night, .5, QEvent::MouseMove);
                    if (!until("reading Night mode leaves Flat checked and the track paused", [&] {
                        return night->property("highlighted").toBool() && presetRow("flat")->property("checked").toBool() &&
                            player.paused && QSettings().value("playbackSettings/equalizer", "flat") == "flat";
                    })) return false;
                    if (!output.isEmpty()) capture().save(output + ".equalizer-menu.png");
                }
                if (!output.isEmpty() && window.width() == 320) capture().save(output + ".equalizer-menu-small.png");
                click(preset, .5);
                if (!until("the preset applies without opening Settings or changing playback state", [&] {
                    return !menu->property("visible").toBool() && !preset->isVisible() && !pageShown("settingsWindow") &&
                        player.paused == paused && QSettings().value("playbackSettings/equalizer") == name;
                })) return false;
                if (QByteArray(name) != "custom")
                    return until("a preset opens no equalizer dialog", [&] { return !pageShown("equalizerDialog"); });
                if (!until("Custom creates its dialog", [&] { return pageShown("equalizerDialog"); })) return false;
                // A Popup is not an item.
                auto *dialog = root.findChild<QObject *>("equalizerDialog");
                auto *bands = visualChild(window.contentItem(), "dialogBands");
                if (!until("Custom opens its bands in a dialog inside the player", [&] {
                    return dialog->property("opened").toBool() && bands && bands->isVisible() &&
                        !item("equalizerWindow")->property("windowed").toBool() && root.property("modalOpen").toBool();
                })) return false;
                if (!output.isEmpty()) capture().save(output + ".equalizer-dialog.png");
                // The dialog's bands change the sound like the ones in Settings.
                auto *bass = visualChild(bands, "equalizerBassSlider");
                auto *levels = qmlContext(&root)->contextProperty("prefs").value<QObject *>();
                const int before = levels->property("customBands").toList().value(0).toInt();
                bass->forceActiveFocus(Qt::TabFocusReason);
                keyPress(Qt::Key_Up);
                keyPress(Qt::Key_Up);
                if (!until("a band in the dialog moves the saved Custom level", [&] {
                    return levels->property("customBands").toList().value(0).toInt() == qMin(12, before + 2) &&
                        visualChild(bands, "equalizerBassValue")->property("text").toString().endsWith(QString::number(qMin(12, before + 2)) + " dB");
                })) return false;
                keyPress(Qt::Key_Escape);
                return until("Escape closes the equalizer dialog and keeps playback state", [&] {
                    return !dialog->property("visible").toBool() && !item("equalizerWindow")->isVisible() &&
                        !root.property("modalOpen").toBool() && player.paused == paused;
                });
            };
            if (!choosePreset("bass") || !choosePreset("custom") || !choosePreset("flat")) return false;
            const auto choose = [&](const QString &name) {
                const bool paused = player.paused;
                const double before = player.position;
                if (!callRoot("openSettings")) return false;
                auto *popup = item("settingsWindow");
                click(item("audioSettings"), .5);
                const auto button = "visualizer_" + name.toLatin1();
                if (!until("Audio settings open during music", [&] {
                    return item(button.constData()) && item(button.constData())->isVisible();
                })) return false;
                // The visualizers come last, so Settings scrolls to the one the keyboard reaches.
                item(button.constData())->forceActiveFocus(Qt::TabFocusReason);
                if (!until("Audio settings scroll to the visualizer", [&] {
                    auto *tile = item(button.constData()), *scroll = item("settingsScroll");
                    const auto box = tile->mapRectToItem(scroll, tile->boundingRect());
                    return box.top() >= 0 && box.bottom() <= scroll->height();
                })) return false;
                click(item(button.constData()), .5);
                if (!until("audio choice applies immediately and preserves playback state", [&] {
                    auto *scene = item("audioVisualizer");
                    return scene && scene->property("style").toString() == name && player.paused == paused &&
                        QSettings().value("playbackSettings/audioView").toString() == name &&
                        (paused ? std::abs(player.position - before) < .05 : player.position > before);
                })) return false;
                QMetaObject::invokeMethod(popup, "close");
                if (!until("audio controls restored after Settings", [&] { return !feedback->isVisible() && !popup->isVisible(); })) return false;
                if (!output.isEmpty()) capture().save(output + "." + name + (paused ? "-paused.png" : ".png"));
                return true;
            };
            auto *colorPrefs = qmlContext(&root)->contextProperty("prefs").value<QObject *>();
            auto *palette = root.findChild<QObject *>("audioPalette");
            if (!colorPrefs || !palette) return false;
            const auto savedAppearance = colorPrefs->property("appearance");
            // Average the scene above the track details, which keep their own colors.
            const auto sceneColor = [&] {
                const auto pixel = capture().copy(40, 10, 720, 380).scaled(1, 1, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
                return pixel.pixelColor(0, 0);
            };
            // Only text and its backdrop remain in this strip, so its extremes give the contrast.
            const auto detailsContrast = [&] {
                const auto luminance = [](const QColor &color) {
                    const auto linear = [](double x) { return x <= .04045 ? x / 12.92 : std::pow((x + .055) / 1.055, 2.4); };
                    return .2126 * linear(color.redF()) + .7152 * linear(color.greenF()) + .0722 * linear(color.blueF());
                };
                const auto image = capture();
                double contrast = 21;
                for (const char *name : {"audioTitle", "audioArtist"}) {
                    auto *text = item(name);
                    const auto ink = text->property("color").value<QColor>();
                    const QRectF area(text->mapToScene({}), QSizeF(text->property("contentWidth").toReal(), text->height()));
                    // Sample just outside the glyphs.
                    for (double x = area.left(); x < area.right(); x += 4) {
                        const auto back = image.pixelColor(int(x), int(area.top()) - 1);
                        const auto front = QColor::fromRgbF(
                            back.redF() + (ink.redF() - back.redF()) * ink.alphaF(),
                            back.greenF() + (ink.greenF() - back.greenF()) * ink.alphaF(),
                            back.blueF() + (ink.blueF() - back.blueF()) * ink.alphaF());
                        const double a = luminance(front), b = luminance(back);
                        contrast = std::min(contrast, (std::max(a, b) + .05) / (std::min(a, b) + .05));
                    }
                }
                return contrast;
            };
            const auto recolor = [&](const QString &source, const QVariantMap &appearance, const char *label, auto matches) {
                const double before = player.position;
                colorPrefs->setProperty("appearance", appearance);
                colorPrefs->setProperty("audioColors", source);
                for (const char *style : {"horizon", "mixtape", "orbit", "jellyfish"}) {
                    colorPrefs->setProperty("audioView", style);
                    if (!until(label, [&] {
                        return palette->property("active").toString() == source && player.paused && player.loaded &&
                            std::abs(player.position - before) < .05 && colorPrefs->property("audioView") == style &&
                            QSettings().value("playbackSettings/audioColors").toString() == source &&
                            matches(sceneColor()) && detailsContrast() >= 4.5;
                    })) {
                        qWarning() << style << sceneColor() << detailsContrast();
                        return false;
                    }
                    if (!output.isEmpty()) capture().save(output + ".colors-" + QString(label).replace(' ', '-') + "-" + style + ".png");
                }
                return true;
            };
            if (!recolor("artwork", savedAppearance.toMap(), "artwork tints every paused visualizer", [](const QColor &color) {
                    return color.red() > color.green() && color.green() > color.blue() && color.red() > color.blue() * 1.5;
                }) ||
                !recolor("theme", {{"mode", 2}, {"selected", -1}}, "Mono dark removes color", [](const QColor &color) {
                    return color.hsvSaturation() < 6 && color.value() < 150;
                }) ||
                !recolor("theme", {{"mode", 1}, {"selected", -1}}, "theme changes recolor the visualizer", [](const QColor &color) {
                    return color.hsvSaturation() < 6 && color.value() > 120;
                }) ||
                !recolor("theme", {{"mode", 1}, {"selected", 2}}, "Paper light keeps details legible", [](const QColor &color) {
                    return color.red() > color.blue() + 10 && color.value() > 120;
                })) return false;
            colorPrefs->setProperty("appearance", savedAppearance);
            colorPrefs->setProperty("audioColors", "original");
            colorPrefs->setProperty("audioView", "horizon");
            if (!until("Original restores the scene's own palette", [&] {
                return palette->property("active") == "original" && sceneColor().hsvSaturation() > 60;
            })) return false;
            if (!choose("mixtape") || !choose("orbit") || !choose("jellyfish")) return false;
            const auto bell = [&] { return capture().copy(300, 80, 200, 110); };
            const auto pausedBell = bell();
            QElapsedTimer still;
            still.start();
            if (!until("Jellyfish shows a blue bell and stays still on pause", [&] {
                if (still.elapsed() < 120) return false;
                int blue = 0;
                for (int y = 0; y < pausedBell.height(); y += 5)
                    for (int x = 0; x < pausedBell.width(); x += 5) {
                        const auto color = pausedBell.pixelColor(x, y);
                        if (color.blue() > 140 && color.blue() > color.red() + 45) ++blue;
                    }
                return blue > 200 && bell() == pausedBell;
            }) || !choose("horizon")) return false;
            auto *prefs = qmlContext(&root)->contextProperty("prefs").value<QObject *>();
            const int keptVolume = player.volume();
            const double keptPosition = player.position;
            // Crop above the playback controls. Nothing here moves while paused.
            const auto artwork = [&](const char *intensity) {
                prefs->setProperty("audioIntensity", intensity);
                processSmokeEvents();
                return capture().copy(0, 0, window.width(), window.height() * .7);
            };
            // Mixtape turns its meters off while paused, so check it during playback below.
            for (const char *name : {"horizon", "orbit", "jellyfish"}) {
                prefs->setProperty("audioView", name);
                if (!until("intensity redraws each paused visualizer without changing playback", [&] {
                    const auto normal = artwork("normal"), gentle = artwork("gentle"), intense = artwork("intense");
                    if (!output.isEmpty()) {
                        gentle.save(output + "." + name + "-gentle.png");
                        intense.save(output + "." + name + "-intense.png");
                    }
                    return gentle != normal && intense != normal && gentle != intense && artwork("normal") == normal &&
                        item("audioVisualizer")->property("style") == name && player.paused &&
                        player.position == keptPosition && player.volume() == keptVolume;
                })) return false;
            }
            prefs->setProperty("audioView", "horizon");
            click(timeline, .5);
            if (!until("seeking in audio keeps pause", [&] {
                return player.paused && player.position > 6 && !item("audioVisualizer")->property("running").toBool();
            })) return false;
            if (!space() || !until("Space resumes visualization in the silent passage", [&] {
                auto *scene = item("audioVisualizer");
                return player.position > 7.6 && player.position < 10 && scene && scene->property("running").toBool() &&
                    scene->property("level").toFloat() < .01f;
            })) return false;
            player.seek(2);
            if (!until("seeking back to music restores the spectrum", [&] {
                return player.position < 6 && item("audioVisualizer")->property("level").toFloat() > .1f;
            })) return false;
            if (!choose("mixtape")) return false;
            const auto lit = [&](const char *intensity) {
                const auto image = artwork(intensity);
                if (!output.isEmpty()) image.save(output + ".mixtape-" + intensity + ".png");
                int count = 0;
                for (int y = 0; y < image.height(); ++y)
                    for (int x = 0; x < image.width(); ++x) {
                        // The gradient behind the title dims these green segments.
                        const auto color = image.pixelColor(x, y);
                        count += color.green() > color.red() + 30 && color.green() > color.blue() + 30;
                    }
                return count;
            };
            if (!until("intensity changes the Mixtape meters during playback", [&] {
                const int gentle = lit("gentle"), intense = lit("intense"), normal = lit("normal");
                return gentle > 0 && gentle < intense && gentle < normal && intense != normal && !player.paused;
            })) return false;
            if (!choose("orbit") || !choose("jellyfish")) return false;
            const auto playingBell = bell();
            if (!until("Jellyfish moves as playback advances", [&] { return bell() != playingBell; })) return false;
            colorPrefs->setProperty("audioColors", "artwork");
            if (!until("artwork colors apply while playing", [&] {
                return palette->property("active") == "artwork" && !player.paused && item("audioVisualizer")->property("running").toBool();
            })) return false;
            {
                const auto filters = [&] {
                    char *value = mpv_get_property_string(player.handle(), "af");
                    const QByteArray text(value);
                    mpv_free(value);
                    return text;
                };
                const auto plays = [&](const char *name) { return player.soundPlaying(AudioEqualizer::preset(name)); };
                const auto music = [&](const char *name) { return QFileInfo(originalFile).dir().filePath(name); };
                if (!filters().isEmpty()) { qCritical("FAIL a flat track plays without filters"); return false; }
                const double before = player.position;
                colorPrefs->setProperty("equalizer", "bass");
                if (filters().isEmpty() || player.paused || std::abs(player.position - before) > .2) {
                    qCritical() << "FAIL a preset applies to the playing track" << filters() << player.position << before;
                    return false;
                }
                if (!until("playback continues with a preset", [&] { return plays("bass") && player.position > before + .3 && !player.paused; })) return false;
                if (!choosePreset("vocal")) return false;
                player.seek(3.);
                if (!filters().contains("f=3500:t=o:w=2:g=4")) { qCritical() << "FAIL a seek keeps the current levels" << filters(); return false; }
                if (!until("seeking keeps playing with the equalizer", [&] { return player.position > 3.2 && !player.paused; })) return false;
                // Custom keeps its levels while a preset plays, and the submenu brings them back.
                QMetaObject::invokeMethod(colorPrefs, "setCustomBand", Q_ARG(int, 0), Q_ARG(int, 5));
                const double moved = player.position;
                if (!until("moving a band applies Custom without restarting the track", [&] {
                    return colorPrefs->property("equalizer") == "custom" && player.position > moved + .3 && !player.paused;
                }) || !choosePreset("bass") || !choosePreset("custom")) return false;
                player.seek(4.);
                // The dialog that Custom opens has raised bass by 2 dB.
                if (!filters().contains("f=60:t=o:w=2:g=7") || !filters().contains("f=3500:t=o:w=2:g=0")) {
                    qCritical() << "FAIL the submenu reapplies the saved Custom levels" << filters();
                    return false;
                }
                if (!choosePreset("vocal")) return false;
                const int usual = player.volume();
                char *format = mpv_get_property_string(player.handle(), "audio-format");
                const bool floating = QByteArray(format) == "float";
                mpv_free(format);
                player.setVolume(100);
                player.seek(2.);
                const bool full = filters().contains("limit=0.125000");
                player.setVolume(50);
                player.seek(3.);
                if (!floating || !full || !filters().contains("limit=1.000000")) {
                    qCritical() << "FAIL a boost uses the room below full volume" << floating << full << filters();
                    return false;
                }
                player.setVolume(usual);
                player.openAt(originalFile, 0);
                if (!until("a video starts with the same Vocal clarity preset as music", [&] {
                    return player.loaded && player.hasVideo && player.audioTracks.size() == 2 && player.position > .1 && !player.paused &&
                        filters().contains("f=3500:t=o:w=2:g=4");
                }) || !choosePreset("night")) return false;
                const auto placed = filters();
                if (!until("Night mode adds compression during video playback", [&] { return plays("night"); }) ||
                    !choosePreset("vocal") || !until("Vocal clarity keeps the bands without compression", [&] { return plays("vocal"); }) ||
                    !choosePreset("night") || !until("Night mode comes back", [&] { return plays("night"); })) return false;
                if (filters() != placed) { qCritical() << "FAIL presets change without replacing the filters" << placed << filters(); return false; }
                player.seek(1.);
                if (!until("Night mode survives a video seek", [&] {
                    return player.position > 1.1 && !player.paused && plays("night") && filters() != placed;
                }) || !choosePreset("flat") || !until("Flat turns off Night mode without a seek", [&] { return plays("flat"); })) return false;
                player.seek(2.);
                if (!until("Flat leaves video playback unfiltered after a seek", [&] {
                    return player.position > 2.2 && !player.paused && filters().isEmpty();
                }) || !choosePreset("bass")) return false;
                if (!until("Bass boost applies to the playing video without a seek", [&] {
                    return plays("bass") && player.position > 2.2 && !player.paused;
                }) || !choosePreset("flat") || !space() || !stopped("pause video in Flat")) return false;
                const double pausedAt = player.position;
                if (!keyPress(Qt::Key_Comma) || !until("stepping back removes the previous boost in Flat", [&] {
                    return player.paused && player.position < pausedAt && filters().isEmpty();
                }) || !space() || !until("resuming after a backstep keeps the video unfiltered", [&] {
                    return !player.paused && player.position > pausedAt + .1 && filters().isEmpty();
                }) || !choosePreset("custom")) return false;
                // The dialog raises the 7 dB saved during music by another 2 dB.
                const bool firstSelected = player.audioTracks.first().toMap()["selected"].toBool();
                player.cycleTrack(true);
                if (!until("switching video audio tracks keeps the edited Custom levels", [&] {
                    return player.audioTracks.first().toMap()["selected"].toBool() != firstSelected &&
                        filters().contains("f=60:t=o:w=2:g=9") && !player.paused;
                }) || !choosePreset("vocal")) return false;
                // Leave this episode in its final five seconds so the later EOF test starts at zero.
                player.seek(8.);
                if (!until("Vocal clarity stays active after seeking in a video", [&] {
                    return player.position > 8.1 && !player.paused && filters().contains("f=3500:t=o:w=2:g=4");
                })) return false;
                player.open(music("Music/Tagged.mp3"));
                if (!until("the next track starts with the equalizer", [&] {
                    return player.loaded && !player.hasVideo && filters().contains("f=3500:t=o:w=2:g=4") && player.position > .1 && !player.paused;
                })) return false;
                colorPrefs->setProperty("equalizer", "flat");
                if (filters().isEmpty()) { qCritical("FAIL returning to Flat keeps the filters while the sound plays"); return false; }
                player.seek(2.);
                if (!filters().isEmpty()) { qCritical() << "FAIL a seek removes flat filters" << filters(); return false; }
                player.open(music("Music/Prelude.m4a"));
                if (!until("a track opened in Flat has no filters", [&] {
                    return player.loaded && player.title == "Prelude.m4a" && player.position > .1 && filters().isEmpty();
                })) return false;
            }
            player.open(QFileInfo(originalFile).dir().filePath("Music/Prelude.m4a"));
            if (!until("a track without a cover keeps the original colors", [&] {
                return player.loaded && player.title == "Prelude.m4a" && palette->property("active") == "original";
            })) return false;
            player.open(QFileInfo(originalFile).dir().filePath("Music/Tagged.mp3"));
            if (!until("the next cover supplies new colors", [&] {
                return player.loaded && player.title == "Tagged.mp3" && palette->property("active") == "artwork";
            })) return false;
            colorPrefs->setProperty("audioColors", "original");
            const auto full = window.size();
            window.resize(320, 200);
            if (!until("compact audio keeps the track title and playing state", [&] {
                auto *title = item("audioTitle");
                return title && title->width() > 100 && title->mapToScene({0, title->height()}).y() < rail->y() &&
                    item("audioPresentation")->property("stateLabel") == "Playing";
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".audio-small.png");
            if (!choosePreset("flat")) return false;
            window.resize(full);
        }
