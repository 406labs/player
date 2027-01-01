        {
            auto *prefs = qmlContext(&root)->contextProperty("prefs").value<QObject *>();
            if (!prefs) return false;
            auto *style = qmlContext(&root)->contextProperty("ui").value<QObject *>();
            if (!until("new profiles start with Mono in System mode", [&] {
                return style && style->property("selected").toInt() == 0 && style->property("mode").toInt() == 0;
            })) return false;
            const auto previousSize = window.size();
            window.resize(960, 860);
            prefs->setProperty("appearance", QVariantMap{{"mode", 2}});
            if (!callRoot("openSettings")) return false;
            auto *popup = item("settingsWindow");
            if (!popup) return false;
            auto shot = [&](const char *name) {
                processSmokeEvents();
                frame();
                processSmokeEvents();
                return output.isEmpty() || capture().save(output + "." + name + ".png");
            };
            auto *dialog = root.findChild<QObject *>("settingsDialog");
            if (!dialog) return false;
            if (!until("settings opens to appearance", [&] {
                return popup->isVisible() && dialog->property("opened").toBool() && item("editTheme") && item("editTheme")->isVisible();
            }) || !shot("appearance")) return false;
            auto mono = [&](Qt::GlobalColor background, Qt::GlobalColor accent) {
                return style && style->property("selected").toInt() == 0 &&
                    style->property("background").value<QColor>() == QColor(background) &&
                    style->property("accent").value<QColor>() == QColor(accent) &&
                    style->property("accentInk").value<QColor>() == QColor(background);
            };
            if (!until("Mono defaults to white on black in dark mode", [&] {
                return mono(Qt::black, Qt::white);
            })) return false;
            const QVariant lightMode = QVariantMap{{"mode", 1}};
            if (!QMetaObject::invokeMethod(style, "appearance", Q_ARG(QVariant, lightMode))) return false;
            if (!until("Mono uses black on white in light mode", [&] {
                return mono(Qt::white, Qt::black) &&
                    QSettings().value("playbackSettings/appearance").toMap().value("selected").toInt() == -1;
            }) || !shot("mono-light")) return false;
            prefs->setProperty("appearance", QVariantMap{{"mode", 2}, {"selected", 3}});
            if (!until("red accent uses white labels", [&] {
                return style->property("accent").value<QColor>() == QColor(Qt::red) &&
                    style->property("accentInk").value<QColor>() == QColor(Qt::white);
            })) return false;
            auto *iconToggle = item("themeAppIcon");
            auto iconMatches = [&](QColor tile, QColor play) {
                return style->property("iconBackground").value<QColor>() == tile &&
                    style->property("iconAccent").value<QColor>() == play;
            };
            // What the window, taskbar and Dock show: badged only in a build made from source.
            auto iconShows = [&](QColor tile, QColor play) {
                const auto shown = QGuiApplication::windowIcon().pixmap(QSize(512, 512), 1.).toImage()
                    .convertToFormat(QImage::Format_ARGB32_Premultiplied);
                return shown == AppIcon::themed(tile, play) && (shown != AppIcon::render(tile, play)) == AppIcon::devBuild();
            };
            if (!until("existing themes leave the app icon Mono by default", [&] {
                return iconMatches(Qt::black, Qt::white) && iconShows(Qt::black, Qt::white);
            })) return false;
#ifdef Q_OS_MACOS
            if (!until("Appearance offers icon matching on macOS, initially off", [&] {
                return iconToggle && iconToggle->isVisible() && !iconToggle->property("checked").toBool();
            })) return false;
            click(iconToggle, .5);
            if (!until("app icon opt-in is saved and uses both theme colors", [&] {
                return QSettings().value("playbackSettings/appearance").toMap().value("themeAppIcon").toBool()
                    && iconMatches(QColor("#0f0f11"), Qt::red) && iconShows(QColor("#0f0f11"), Qt::red);
            })) return false;
#else
            prefs->setProperty("appearance", QVariantMap{{"mode", 2}, {"selected", 3}, {"themeAppIcon", true}});
            if (!until("Appearance hides icon matching and ignores a saved opt-in", [&] {
                return (!iconToggle || !iconToggle->isVisible()) && !style->property("themeAppIcon").toBool()
                    && iconMatches(Qt::black, Qt::white);
            })) return false;
#endif
            if (!QMetaObject::invokeMethod(style, "appearance", Q_ARG(QVariant, lightMode))) return false;
            if (!until("light palette keeps the selected theme", [&] {
                return style->property("background").value<QColor>() == QColor("#f0f1f3");
            }) || !shot("light")) return false;
#ifdef Q_OS_MACOS
            if (!until("the Mac app icon follows the light palette", [&] {
                return iconMatches(QColor("#f0f1f3"), QColor("#e00000"));
            })) return false;
            click(iconToggle, .5);
            if (!until("turning off themed icons restores Mono without changing the theme", [&] {
                return iconMatches(Qt::black, Qt::white) && style->property("selected").toInt() == 4
                    && !QSettings().value("playbackSettings/appearance").toMap().value("themeAppIcon", true).toBool();
            })) return false;
            click(iconToggle, .5);
#else
            if (!until("the app icon stays Mono in light mode", [&] {
                return iconMatches(Qt::black, Qt::white);
            })) return false;
#endif
            click(item("resetAppearance"), .5);
            if (!until("reset appearance also clears app icon opt-in", [&] {
                return !prefs->property("appearance").toMap().value("themeAppIcon").toBool() && style->property("selected").toInt() == 0
                    && style->property("mode").toInt() == 0 && iconMatches(Qt::black, Qt::white);
            })) return false;
            prefs->setProperty("appearance", QVariantMap{{"mode", 2}, {"selected", 3}});
            click(item("duplicateTheme"), .5);
            if (!until("Create new opens a draft of the current theme", [&] {
                return item("duplicateTheme")->property("text") == "Create new…" && item("themeName") &&
                    item("themeName")->property("text") == "Youtube copy";
            })) return false;
            click(item("cancelTheme"), .5);
            if (!until("cancel preserves selected theme", [&] {
                return item("editTheme")->isVisible() && !prefs->property("appearance").toMap().contains("custom");
            })) return false;
            click(item("duplicateTheme"), .5);
            frame();
            click(item("saveTheme"), .5);
            if (!until("save selects a persistent paired palette", [&] {
                const auto saved = QSettings().value("playbackSettings/appearance").toMap();
                const auto custom = saved["custom"].toList();
                if (saved["selected"].toInt() != 5 || custom.size() != 3 || style->property("selected").toInt() != 6) return false;
                auto copy = custom.last().toMap();
                copy["name"] = "Youtube";
                return copy == custom.first().toMap();
            })) return false;
            prefs->setProperty("appearance", QVariantMap{{"mode", 2}, {"selected", 0}});
            if (!until("theme updates the player immediately", [&] {
                return root.property("accent").value<QColor>() == QColor("#a8d4e0");
            })) return false;
            prefs->setProperty("appearance", QVariantMap{{"mode", 2}});
            click(item("controllerSettings"), .5);
            if (!until("controller preview uses actual rail height", [&] {
                return item("previewRail") && item("previewRail")->height() == 48;
            })) return false;
            click(item("show_previous"), .5);
            if (!until("previous and next hidden in preview and player", [&] {
                return !rail->findChild<QQuickItem *>("previous")->isVisible() &&
                    !item("previewRail")->findChild<QQuickItem *>("next")->isVisible();
            })) return false;
            click(item("heightSlider"), .7);
            if (!until("height slider resizes both rails", [&] {
                return rail->height() > 80 && rail->height() == item("previewRail")->height();
            })) return false;
            {
                // From 78 to 140 the last of the 4 pt steps is only 2 pt.
                const auto saveHeight = [&](int height) {
                    prefs->setProperty("controller", QVariantMap{{"arrangement", 1}, {"height", height}});
                };
                const auto saved = [&] { return QSettings().value("playbackSettings/controller").toMap()["height"].toDouble(); };
                auto *slider = item("heightSlider");
                const auto position = [&](double height) { return (height - 78) / 62; };
                const auto at = [&](double height) {
                    return slider->mapToScene({5 + position(height) * (slider->width() - 10), slider->height() / 2});
                };
                const auto stops = [&](double height) {
                    return item("heightValue")->property("text") == QString("%1 pt").arg(height) &&
                        std::abs(slider->property("position").toDouble() - position(height)) < 1e-6;
                };
                const auto marks = [&](QQuickItem *of) {
                    QList<double> places;
                    for (auto *mark : of->property("background").value<QQuickItem *>()->childItems())
                        if (mark->width() == 1) places << mark->x() / (of->width() - 10);
                    return places;
                };
                saveHeight(100);
                if (!until("a saved controller height between two marks stays", [&] {
                    return slider->property("from") == 78 && stops(100) && saved() == 100;
                })) return false;
                const auto places = marks(slider);
                bool placed = places.size() == 17 && marks(item("gapSlider")).size() == 9 && marks(item("thicknessSlider")).size() == 15;
                for (int i = 0; placed && i < 17; ++i) placed = std::abs(places[i] - position(qMin(140, 78 + 4 * i))) < 1e-6;
                if (!placed) { qCritical() << "FAIL each mark is where the controller height stops" << places; return false; }
                qInfo("PASS each mark is where the controller height stops");
                mouse(at(100), QEvent::MouseButtonPress, Qt::LeftButton);
                const struct { double pointer, height; } moves[] = {{101, 102}, {103.5, 102}, {104.5, 106}, {137, 138}, {150, 140}, {130.5, 130}};
                for (const auto &move : moves) {
                    mouse(at(move.pointer), QEvent::MouseMove, Qt::LeftButton);
                    if (!until("the controller height jumps from mark to mark while dragged", [&] {
                        return slider->property("pressed").toBool() && stops(move.height) && saved() == move.height;
                    })) return false;
                }
                mouse(at(130.5), QEvent::MouseButtonRelease, Qt::NoButton);
                mouse(at(91), QEvent::MouseButtonPress, Qt::LeftButton);
                mouse(at(91), QEvent::MouseButtonRelease, Qt::NoButton);
                if (!until("a click on the track lands on a mark", [&] { return stops(90) && saved() == 90; })) return false;
                slider->forceActiveFocus(Qt::TabFocusReason);
                const struct { int from; Qt::Key key; int to; } keys[] = {{100, Qt::Key_Right, 102}, {100, Qt::Key_Left, 98},
                    {98, Qt::Key_Left, 94}, {138, Qt::Key_Right, 140}, {140, Qt::Key_Right, 140}, {140, Qt::Key_Left, 138}, {78, Qt::Key_Left, 78}};
                for (const auto &step : keys) {
                    saveHeight(step.from);
                    if (!until("the controller height is set before a key", [&] { return stops(step.from); })) return false;
                    keyPress(step.key);
                    if (!until("arrow keys move the controller height to the next mark", [&] { return stops(step.to) && saved() == step.to; })) return false;
                }
            }
            prefs->setProperty("controller", QVariantMap{{"size", 0}, {"thickness", 5}, {"time", 1},
                {"volume", false}, {"audio", false}, {"cc", false}, {"full", false}});
            if (!shot("controller")) return false;
            click(item("resetLayout"), .5);
            if (!until("layout reset restores visible buttons", [&] {
                return rail->height() == 48 && rail->findChild<QQuickItem *>("previous")->isVisible();
            })) return false;
            const auto settingsCard = [](QQuickItem *control) {
                while (control && control->metaObject()->indexOfProperty("contents") < 0) control = control->parentItem();
                return control;
            };
            const auto sameCard = [&](const char *a, const char *b) {
                auto *card = settingsCard(item(a));
                return card && card == settingsCard(item(b));
            };
            // Settings scrolls to a control reached with the keyboard, so tests scroll before they click.
            const auto scrollTo = [&](QQuickItem *control) {
                auto *scroll = item("settingsScroll");
                if (!control || !scroll) return false;
                // Lay out earlier changes first, so nothing moves the control after the scroll.
                processSmokeEvents();
                frame();
                control->forceActiveFocus(Qt::TabFocusReason);
                return until("Settings scrolls to the control", [&] {
                    const auto box = control->mapRectToItem(scroll, control->boundingRect());
                    return control->isVisible() && box.top() >= 0 && box.bottom() <= scroll->height();
                });
            };
            if (!until("the Playback group has no General page", [&] { return item("videoSettings") && !item("generalSettings"); })) return false;
            click(item("videoSettings"), .5);
            if (!until("Video contains only video settings", [&] {
                auto *video = item("makeDefault"), *status = item("defaultPlayerStatus");
                return video && status && status->isVisible() && status->width() > 0 &&
                    video->isVisible() && !video->isEnabled() && !item("makeAudioDefault") &&
                    item("videoCompletionChoice") && !item("audioCompletionChoice") &&
                    item("timelinePreviews") && item("autoIntro") && !item("visualizer_horizon") &&
                    !item("rememberVolume") && !item("rememberAudioChoice") && !item("rememberSubtitleChoice") &&
                    item("restoreVideoButton") && !item("restoreAudioButton");
            }) || !until("the default video player has a card of its own", [&] {
                return settingsCard(item("makeDefault")) && !sameCard("makeDefault", "videoCompletionChoice");
            }) || !shot("playback")) return false;
            const auto defaultFolder = qualityPrefs->screenshotFolder();
            const auto customFolder = QFileInfo(originalFile).absolutePath();
            qualityPrefs->setScreenshotFolder(customFolder);
            if (!until("Video shows and remembers the chosen screenshot folder", [&] {
                auto *path = item("screenshotFolder");
                return path && path->property("text").toString().contains(QDir::toNativeSeparators(customFolder)) &&
                    QSettings().value("playbackSettings/screenshotFolder") == QDir::toNativeSeparators(customFolder);
            })) return false;
            if (!QMetaObject::invokeMethod(item("resetScreenshotFolder"), "clicked") ||
                !until("Use default restores the automatic screenshot folder", [&] {
                    return !defaultFolder.isEmpty() && qualityPrefs->screenshotFolder() == defaultFolder &&
                        !QSettings().contains("playbackSettings/screenshotFolder");
                })) return false;
            const auto defaultClips = qualityPrefs->clipFolder();
            qualityPrefs->setClipFolder(customFolder + "/");
            if (!until("Video shows and remembers the chosen clip folder in the same card", [&] {
                auto *path = item("clipFolder");
                return path && path->property("text").toString().endsWith(QDir::toNativeSeparators(customFolder)) &&
                    path->parentItem() == item("screenshotFolder")->parentItem() &&
                    QSettings().value("playbackSettings/clipFolder") == QDir::toNativeSeparators(customFolder);
            })) return false;
            if (!QMetaObject::invokeMethod(item("resetClipFolder"), "clicked") ||
                !until("Use default restores the clip folder", [&] {
                    return defaultClips.endsWith("Player Clips") && qualityPrefs->clipFolder() == defaultClips &&
                        !QSettings().contains("playbackSettings/clipFolder");
                })) return false;
            QMetaObject::invokeMethod(item("videoCompletionChoice"), "chosen", Q_ARG(int, 3));
            if (!until("video autoplay changes without affecting audio", [&] {
                return player.videoPolicy() == "never" && player.audioPolicy() == "ask" &&
                    QSettings().value("videoCompletion") == "never";
            })) return false;
            const auto visualizerGridFits = [&] {
                auto *horizon = item("visualizer_horizon"), *mixtape = item("visualizer_mixtape");
                auto *orbit = item("visualizer_orbit"), *jelly = item("visualizer_jellyfish");
                for (auto *tile : {horizon, mixtape, orbit, jelly}) {
                    if (!tile || !tile->isVisible() || tile->width() < 160 || tile->height() < 50) return false;
                    const auto corner = tile->mapToScene({tile->width(), tile->height()});
                    if (corner.x() > window.width() || corner.y() > window.height() ||
                        tile->mapToItem(item("settingsScroll"), QPointF()).y() < 0) return false;
                }
                return horizon->x() == orbit->x() && mixtape->x() == jelly->x() &&
                    horizon->y() == mixtape->y() && orbit->y() == jelly->y() &&
                    horizon->x() + horizon->width() < mixtape->x() && horizon->y() + horizon->height() < orbit->y();
            };
            click(item("audioSettings"), .5);
            if (!until("Audio opens with its defaults", [&] {
                auto *audio = item("makeAudioDefault"), *status = item("defaultAudioPlayerStatus");
                return audio && status && status->isVisible() && status->width() > 0 && audio->isVisible() &&
                    !audio->isEnabled() && !item("makeDefault") && !item("timelinePreviews") && !item("autoIntro") &&
                    item("audioCompletionChoice") && !item("videoCompletionChoice") && item("visualizer_horizon")->property("chosen").toBool() &&
                    prefs->property("audioColors") == "original" && item("audioColors")->property("current").toInt() == 0 &&
                    item("visualizerIntensity") && item("visualizerIntensity")->property("current").toInt() == 1 &&
                    item("evenLoudness") && !item("evenLoudness")->property("checked").toBool() && !player.loudness.enabled();
            }) || !shot("audio-settings")) return false;
            if (!until("Audio lists its settings in order, with the visualizer last", [&] {
                double bottom = -1;
                for (auto name : {"makeAudioDefault", "audioCompletionChoice", "crossfadeSlider", "rememberVolume", "evenLoudness",
                                  "equalizerSounds", "rememberAudioChoice", "clearAudioChoice", "visualizer_horizon", "restoreAudioButton"}) {
                    auto *control = item(name);
                    if (!control || control->mapToScene({}).y() <= bottom) return false;
                    bottom = control->mapToScene({}).y();
                }
                return true;
            }) || !until("related audio settings share a card", [&] {
                return !sameCard("makeAudioDefault", "audioCompletionChoice") && sameCard("audioCompletionChoice", "crossfadeSlider") &&
                    sameCard("rememberVolume", "evenLoudness") && sameCard("evenLoudness", "equalizerSounds") &&
                    !sameCard("equalizerSounds", "rememberAudioChoice") && !sameCard("crossfadeSlider", "rememberVolume");
            }) || !until("crossfade that is off says what it needs", [&] {
                return !item("crossfadeSlider")->isEnabled() &&
                    item("crossfadeHint")->property("text") == QStringLiteral("Crossfade needs “Always load next”.");
            })) return false;
            QMetaObject::invokeMethod(item("evenLoudness"), "click");
            if (!until("evening out loudness is saved and reaches playback", [&] {
                return item("evenLoudness")->property("checked").toBool() && prefs->property("evenLoudness").toBool() &&
                    player.loudness.enabled() && QSettings().value("playbackSettings/evenLoudness").toBool();
            })) return false;
            QMetaObject::invokeMethod(item("audioCompletionChoice"), "chosen", Q_ARG(int, 1));
            if (!until("audio autoplay changes without affecting video", [&] {
                return player.audioPolicy() == "always" && player.videoPolicy() == "never" &&
                    QSettings().value("audioCompletion") == "always";
            }) || !shot("audio-autoplay")) return false;
            const auto intensityChoice = [&](const char *name) { return visualChild(item("visualizerIntensity"), name); };
            if (!scrollTo(intensityChoice("segmentIntense")) || !until("the visualizers fill a two-by-two grid", visualizerGridFits)) return false;
            click(item("visualizer_mixtape"), .5);
            if (!until("Mixtape is saved without changing the video", [&] {
                return QSettings().value("playbackSettings/audioView") == "mixtape" &&
                    item("visualizer_mixtape")->property("chosen").toBool() && !item("audioPresentation") && player.hasVideo;
            })) return false;
            const auto colorChoice = [&](const char *name) -> QQuickItem * {
                // Repeater delegates have a visual parent only.
                auto *row = item("audioColors");
                if (row) for (auto *segment : row->childItems()) if (segment->objectName() == name) return segment;
                return nullptr;
            };
            click(colorChoice("segmentApp theme"), .5);
            if (!until("visualizer colors are saved without changing the scene", [&] {
                return QSettings().value("playbackSettings/audioColors") == "theme" &&
                    QSettings().value("playbackSettings/audioView") == "mixtape" &&
                    root.findChild<QObject *>("audioPalette")->property("active") == "theme" && player.hasVideo;
            }) || !shot("audio-theme-colors")) return false;
            click(colorChoice("segmentAlbum artwork"), .5);
            if (!until("artwork colors fall back to Original without a cover", [&] {
                return QSettings().value("playbackSettings/audioColors") == "artwork" &&
                    root.findChild<QObject *>("audioPalette")->property("active") == "original";
            }) || !shot("audio-artwork-colors")) return false;
            click(item("visualizerIntensity"), .9);
            if (!until("Intense is saved without changing the visualizer", [&] {
                return QSettings().value("playbackSettings/audioIntensity") == "intense" &&
                    item("visualizerIntensity")->property("current").toInt() == 2 &&
                    prefs->property("audioView") == "mixtape";
            }) || !shot("audio-intensity")) return false;
            {
                auto *scroll = item("settingsScroll");
                const auto inView = [&](QQuickItem *control) {
                    const auto box = control->mapRectToItem(scroll, control->boundingRect());
                    return control->isVisible() && box.top() >= 0 && box.bottom() <= scroll->height() && box.right() <= scroll->width();
                };
                const auto sound = [&](const char *name) -> QQuickItem * {
                    for (auto *segment : item("equalizerSounds")->childItems()) if (segment->objectName() == name) return segment;
                    return nullptr;
                };
                const auto filters = [&] {
                    char *value = mpv_get_property_string(player.handle(), "af");
                    const QByteArray text(value);
                    mpv_free(value);
                    return text;
                };
                const auto labelled = [&](const char *name, const QString &text) { return item(name)->property("text") == text; };
                item("crossfadeSlider")->forceActiveFocus(Qt::TabFocusReason);
                if (!until("crossfade starts off and scrolls into view", [&] {
                    return inView(item("crossfadeSlider")) && item("crossfadeHint")->isVisible() && labelled("crossfadeValue", "Off");
                })) return false;
                for (int i = 0; i < 14; ++i) keyPress(Qt::Key_Right);
                if (!until("crossfade stops at twelve seconds", [&] { return labelled("crossfadeValue", "12 s"); })) return false;
                for (int i = 0; i < 7; ++i) keyPress(Qt::Key_Left);
                if (!until("arrow keys change crossfade by one second", [&] {
                    return labelled("crossfadeValue", "5 s") && QSettings().value("playbackSettings/crossfade") == 5 &&
                        item("crossfadeHint")->property("text").toString().startsWith("Blends");
                }) || !shot("crossfade")) return false;
                {
                    // Crossfade is stepped: the handle snaps to whole seconds while held, with a tick for each one.
                    auto *slider = item("crossfadeSlider");
                    const auto at = [&](double seconds) {
                        return slider->mapToScene({5 + seconds / 12 * (slider->width() - 10), slider->height() / 2});
                    };
                    const auto ticks = [&] {
                        const auto marks = slider->property("background").value<QQuickItem *>()->childItems();
                        return std::count_if(marks.begin(), marks.end(), [](QQuickItem *mark) { return mark->width() == 1; });
                    };
                    mouse(at(5), QEvent::MouseButtonPress, Qt::LeftButton);
                    for (double seconds = 5.2; seconds <= 7.4; seconds += .2) mouse(at(seconds), QEvent::MouseMove, Qt::LeftButton);
                    if (!until("the crossfade handle snaps to whole seconds while dragged", [&] {
                        return slider->property("pressed").toBool() && std::abs(slider->property("position").toDouble() - 7. / 12) < 1e-6 &&
                            labelled("crossfadeValue", "7 s") && ticks() == 13;
                    })) return false;
                    mouse(at(7.4), QEvent::MouseButtonRelease, Qt::NoButton);
                    if (!until("dragging crossfade saves whole seconds", [&] {
                        return QSettings().value("playbackSettings/crossfade") == 7;
                    })) return false;
                    keyPress(Qt::Key_Left);
                    keyPress(Qt::Key_Left);
                    if (!until("crossfade returns to five seconds", [&] { return labelled("crossfadeValue", "5 s"); })) return false;
                }
                for (const char *policy : {"ask", "history", "never"}) {
                    player.setAudioPolicy(policy);
                    if (!until("crossfade is disabled, names the setting it needs and keeps its length", [&] {
                        return !item("crossfadeSlider")->isEnabled() && labelled("crossfadeValue", "5 s") &&
                            labelled("crossfadeHint", QStringLiteral("Crossfade needs “Always load next”. Your 5 s setting is saved.")) &&
                            QSettings().value("playbackSettings/crossfade") == 5;
                    })) return false;
                }
                if (!shot("crossfade-disabled")) return false;
                click(item("crossfadeSlider"), .9);
                player.setAudioPolicy("always");
                if (!until("crossfade returns with its saved length", [&] {
                    return item("crossfadeSlider")->isEnabled() && labelled("crossfadeValue", "5 s") &&
                        QSettings().value("playbackSettings/crossfade") == 5 &&
                        item("crossfadeHint")->property("text").toString().startsWith("Blends");
                })) return false;
                // The bands come from a Repeater, so they are only in the visual tree.
                const auto band = [&](const char *key, const char *part = "Slider") {
                    return visualChild(window.contentItem(), (QByteArray("equalizer") + key + part).constData());
                };
                const auto shows = [&](const char *key, const QString &text) {
                    auto *value = band(key, "Value");
                    return value && value->property("text") == text;
                };
                const auto bandsShow = [&](const QStringList &texts) {
                    const char *keys[] = {"Bass", "LowMids", "Mids", "Presence", "Treble"};
                    for (int i = 0; i < 5; ++i) if (!shows(keys[i], texts[i])) return false;
                    return true;
                };
                const QStringList zero(5, "0 dB");
                // The bands grow open, and the smoke renderer advances animations only as it draws.
                const auto opened = [&] { return item("equalizerTuning")->property("progress").toDouble() == 1; };
                // Settings scrolls to a control reached with the keyboard, so tests scroll before they click.
                const auto choose = [&](const char *segment) {
                    sound(segment)->forceActiveFocus(Qt::TabFocusReason);
                    if (!until("the equalizer choice scrolls into view", [&] { return inView(sound(segment)); })) return false;
                    click(sound(segment), .5);
                    return true;
                };
                sound("segmentFlat")->forceActiveFocus(Qt::TabFocusReason);
                if (!until("the equalizer starts flat without bands", [&] {
                    return inView(item("equalizerHint")) && labelled("equalizerHint", "Videos and music. Flat makes no adjustment.") &&
                        inView(sound("segmentCustom")) && sound("segmentFlat")->property("active").toBool() &&
                        band("Bass") && !band("Bass")->isVisible() && prefs->property("equalizer") == "flat";
                }) || !shot("equalizer-flat")) return false;
                const auto preview = [&](const char *text) {
                    return item("equalizerHint")->property("text").toString().contains(text) &&
                        prefs->property("equalizer") == "flat" && filters().isEmpty() && !band("Bass")->isVisible();
                };
                pointer(sound("segmentNight mode"), .5, QEvent::MouseMove);
                if (!until("hover explains Night mode without changing the sound", [&] {
                    return preview("Lift quiet dialogue and soften loud effects.");
                }) || !shot("equalizer-hover")) return false;
                pointer(item("equalizerHint"), .5, QEvent::MouseMove);
                if (!until("leaving the presets restores the selected description", [&] {
                    return labelled("equalizerHint", "Videos and music. Flat makes no adjustment.");
                })) return false;
                keyPress(Qt::Key_Left);
                if (!until("keyboard focus explains Custom without opening the bands", [&] {
                    return preview("Adjust five bands") && sound("segmentCustom")->hasActiveFocus();
                })) return false;
                keyPress(Qt::Key_Left);
                keyPress(Qt::Key_Left);
                if (!until("Vocal clarity describes voices without applying a preset", [&] {
                    return preview("Help voices stand out over music.") && sound("segmentVocal clarity")->hasActiveFocus();
                })) return false;
                keyPress(Qt::Key_Right);
                if (!until("keyboard focus explains Night mode before selection", [&] {
                    return preview("Lift quiet dialogue") && sound("segmentNight mode")->hasActiveFocus();
                })) return false;
                keyPress(Qt::Key_Return);
                if (!until("Enter applies the previewed preset", [&] {
                    return prefs->property("equalizer") == "night" && player.soundPlaying(AudioEqualizer::preset("night")) &&
                        labelled("equalizerHint", "Videos and music. Lift quiet dialogue and soften loud effects.");
                })) return false;
                if (!choose("segmentCustom") || !until("Custom shows five bands at zero and scrolls them into view", [&] {
                    return prefs->property("equalizer") == "custom" && band("Bass")->isVisible() && band("Treble")->isVisible() &&
                        opened() && inView(band("Treble")) && inView(item("resetEqualizer")) && bandsShow(zero);
                })) return false;
                {
                    // Drag the bass handle from 0 dB to +6 dB.
                    auto *bass = band("Bass");
                    const auto at = [&](double gain) {
                        return bass->mapToScene({bass->width() / 2, 8 + (12 - gain) / 24 * (bass->height() - 16)});
                    };
                    mouse(at(0), QEvent::MouseButtonPress, Qt::LeftButton);
                    for (double gain = .5; gain <= 6; gain += .5) mouse(at(gain), QEvent::MouseMove, Qt::LeftButton);
                    mouse(at(6), QEvent::MouseButtonRelease, Qt::NoButton);
                }
                if (!until("dragging a band equalizes the open video and saves the gain", [&] {
                    return player.hasVideo && filters().contains("equalizer@band0") &&
                        shows("Bass", "+6 dB") && prefs->property("equalizer") == "custom" &&
                        QSettings().value("playbackSettings/equalizerBass") == 6;
                })) return false;
                band("Treble")->forceActiveFocus(Qt::TabFocusReason);
                for (const auto key : {Qt::Key_Down, Qt::Key_Down, Qt::Key_Down, Qt::Key_Down, Qt::Key_Right, Qt::Key_Up, Qt::Key_Left})
                    keyPress(key);
                if (!until("arrow keys move a band by one decibel and the value shows its sign", [&] {
                    return shows("Treble", QStringLiteral("−3 dB")) && QSettings().value("playbackSettings/equalizerTreble") == -3 &&
                        band("Treble")->property("value").toInt() == -3;
                }) || !shot("equalizer-custom")) return false;
                if (!choose("segmentBass boost") || !until("a preset hides the Custom bands", [&] {
                    return prefs->property("equalizer") == "bass" && !band("Bass")->isVisible();
                }) || !choose("segmentNight mode") || !until("Night mode in Audio settings compresses the open video", [&] {
                    return prefs->property("equalizer") == "night" && player.soundPlaying(AudioEqualizer::preset("night")) &&
                        sound("segmentNight mode")->property("active").toBool();
                }) || !shot("equalizer-night")) return false;
                {
                    // Preferences changes its player's rendering, so load these with another one.
                    PreviewImages images;
                    Playback spare(&images, history, true);
                    Preferences reopened(spare);
                    if (reopened.property("crossfade") != 5 || reopened.property("equalizer") != "night" ||
                        reopened.property("customBands") != QVariantList{6, 0, 0, 0, -3}) {
                        qCritical() << "FAIL crossfade and the equalizer load their saved values" << reopened.property("customBands");
                        return false;
                    }
                    QSettings saved;
                    saved.setValue("playbackSettings/crossfade", 40);
                    saved.setValue("playbackSettings/equalizer", "louder");
                    saved.setValue("playbackSettings/equalizerBass", 99);
                    saved.setValue("playbackSettings/equalizerTreble", "high");
                    Preferences repaired(spare);
                    if (repaired.property("crossfade") != 12 || repaired.property("equalizer") != "flat" ||
                        repaired.property("customBands") != QVariantList{12, 0, 0, 0, 0}) {
                        qCritical() << "FAIL invalid crossfade and equalizer settings load as valid ones" << repaired.property("customBands");
                        return false;
                    }
                    qInfo("PASS crossfade and the equalizer load saved values and repair invalid ones");
                }
                if (!choose("segmentCustom") || !until("Custom returns with its own levels and no compression", [&] {
                    return opened() && player.soundPlaying(AudioEqualizer::Sound{{6, 0, 0, 0, -3}}) && band("Bass")->isVisible() &&
                        bandsShow({"+6 dB", "0 dB", "0 dB", "0 dB", QStringLiteral("−3 dB")});
                })) return false;
                const auto size = window.size();
                window.resize(660, 360);
                item("audioSettings")->forceActiveFocus(Qt::TabFocusReason);
                bool reached = false;
                QSet<QQuickItem *> bands;
                // macOS otherwise moves Tab only between text fields and lists.
                auto *hints = QGuiApplication::styleHints();
                const auto tabs = hints->tabFocusBehavior();
                hints->setTabFocusBehavior(Qt::TabFocusAllControls);
                for (int i = 0; i < 60 && !reached; ++i) {
                    keyPress(Qt::Key_Tab);
                    processSmokeEvents();
                    auto *focused = window.activeFocusItem();
                    if (!focused) continue;
                    const auto hidden = [&] { return scroll->isAncestorOf(focused) && focused->property("visualFocus").toBool() && !inView(focused); };
                    // The layout settles over a few frames after a resize.
                    QElapsedTimer settling;
                    settling.start();
                    while (hidden() && settling.elapsed() < 3000) { processSmokeEvents(); frame(); }
                    if (hidden()) {
                        qCritical() << "FAIL Tab keeps the focused control in view" << focused;
                        if (!output.isEmpty()) capture().save(output + ".failed.png");
                        return false;
                    }
                    if (focused->objectName().startsWith("equalizer") && focused->objectName().endsWith("Slider")) bands.insert(focused);
                    reached = focused == item("resetEqualizer");
                }
                hints->setTabFocusBehavior(tabs);
                if (!until("Tab reaches every band and Reset bands in a small window", [&] { return reached && bands.size() == 5; }) ||
                    !shot("equalizer-small")) return false;
                click(item("resetEqualizer"), .5);
                if (!until("Reset bands returns the levels to zero and stays in Custom", [&] {
                    return bandsShow(zero) && prefs->property("equalizer") == "custom" &&
                        QSettings().value("playbackSettings/equalizerBass") == 0;
                })) return false;
                prefs->setProperty("equalizer", "bass");
                QMetaObject::invokeMethod(prefs, "setCustomBand", Q_ARG(int, 2), Q_ARG(int, 4));
                if (!until("setting a band from code selects Custom", [&] {
                    return prefs->property("equalizer") == "custom" && shows("Mids", "+4 dB");
                })) return false;
                window.resize(size);
            }
            click(item("videoSettings"), .5);
            if (!until("Video restores the rendering controls", [&] {
                return item("renderingChoiceInput") && item("renderingChoiceInput")->isVisible() && item("makeDefault") &&
                    item("videoCompletionChoice") && item("videoCompletionChoice")->property("currentIndex").toInt() == 3;
            }) || !shot("video-autoplay")) return false;
            auto *quality = item("renderingChoiceInput");
            if (!quality) return false;
            // Move to the field before clicking so the last playback hover cannot select a popup row.
            pointer(quality, .5, QEvent::MouseMove);
            click(quality, .5);
            auto *menu = quality->property("popup").value<QObject *>();
            if (!until("compact quality menu aligns with its field", [&] {
                auto *bg = menu ? menu->property("background").value<QQuickItem *>() : nullptr;
                return bg && bg->isVisible() && bg->height() == 80 && bg->width() == quality->width()
                    && bg->mapToScene({}).toPoint() == quality->mapToScene({0, quality->height() + 4}).toPoint()
                    && quality->property("highlightedIndex").toInt() == 0;
            }) || !shot("choices")) return false;
            keyPress(Qt::Key_Down);
            if (!until("menu highlight moves without changing quality", [&] {
                return quality->property("highlightedIndex").toInt() == 1 && prefs->property("quality").toInt() == 0;
            }) || !shot("choices-highlight")) return false;
            keyPress(Qt::Key_Return);
            if (!until("Return commits the highlighted option", [&] {
                return !menu->property("visible").toBool() && prefs->property("quality").toInt() == 1;
            })) return false;
            if (!until("efficient rendering profile", [&] { return scale() == "bilinear"; })) return false;
            prefs->setProperty("quality", 2);
            if (!until("saved quality and effective renderer agree with Settings", [&] {
                auto *status = item("renderingStatus");
                return scale() == highScale && QSettings().value("playbackSettings/quality").toInt() == 2 &&
                    status && status->property("text").toString().contains("Software rendering") == softwareVideo;
            })) return false;
            click(item("keyContinues"), .5);
            if (!until("Video can let the Play/Pause key continue the last video", [&] {
                return QSettings().value("playbackSettings/keyContinues").toBool();
            })) return false;
            if (!scrollTo(item("rememberAspect"))) return false;
            click(item("rememberAspect"), .5);
            if (!until("Video can remember each file's aspect ratio", [&] {
                return QSettings().value("playbackSettings/rememberAspect").toBool();
            })) return false;
            if (!scrollTo(item("timelinePreviews"))) return false;
            click(item("timelinePreviews"), .5);
            if (!until("preview setting switches off", [&] { return !prefs->property("previews").toBool(); })) return false;
            if (!scrollTo(item("autoIntro"))) return false;
            click(item("autoIntro"), .5);
            if (!until("intro preference is saved", [&] {
                return QSettings().value("segments/intro").toBool();
            })) return false;
            if (!scrollTo(item("autoBreak"))) return false;
            click(item("autoBreak"), .5);
            if (!until("break preference is saved", [&] {
                return QSettings().value("segments/break").toBool();
            })) return false;
            const auto italian = QVariantMap{{"language", "it"}}, spanish = QVariantMap{{"language", "es"}};
            QSettings().setValue("trackChoices/audio", italian);
            QSettings().setValue("trackChoices/subtitles", spanish);
            qualityPrefs->setScreenshotFolder(customFolder);
            qualityPrefs->setClipFolder(customFolder);
            if (!scrollTo(item("restoreVideoButton")) || !until("the note about what a restore button resets scrolls along", [&] {
                auto *footer = item("restoreVideo"), *scroll = item("settingsScroll");
                return footer->height() > 40 && footer->mapToItem(scroll, {0, footer->height()}).y() <= scroll->height();
            }) || !shot("video-restore")) return false;
            click(item("restoreVideoButton"), .5);
            if (!until("Video restores its own defaults, including intros and folders", [&] {
                return prefs->property("previews").toBool() && !prefs->property("rememberAspect").toBool() && !prefs->property("keyContinues").toBool() &&
                    prefs->property("quality").toInt() == 0 && player.videoPolicy() == "ask" && !QSettings().value("segments/intro").toBool() && !QSettings().value("segments/break").toBool() &&
                    !qualityPrefs->customScreenshotFolder() && !qualityPrefs->customClipFolder();
            }) || !until("restoring Video leaves Audio and Subtitles alone", [&] {
                QSettings settings;
                return player.audioPolicy() == "always" && prefs->property("audioView") == "mixtape" &&
                    prefs->property("crossfade").toInt() == 5 && prefs->property("evenLoudness").toBool() &&
                    settings.value("trackChoices/audio") == italian && settings.value("trackChoices/subtitles") == spanish;
            })) return false;
            click(item("audioSettings"), .5);
            if (!until("Audio shows the last audio choice", [&] {
                return item("lastAudioChoice") && item("lastAudioChoice")->property("text") == "Last choice: Italian" &&
                    item("clearAudioChoice")->isEnabled() && item("rememberAudioChoice")->property("checked").toBool();
            }) || !scrollTo(item("clearAudioChoice"))) return false;
            click(item("clearAudioChoice"), .5);
            if (!until("clearing the audio choice keeps the subtitle one", [&] {
                return item("lastAudioChoice")->property("text") == "Last choice: File default" && !item("clearAudioChoice")->isEnabled() &&
                    !QSettings().contains("trackChoices/audio") && QSettings().value("trackChoices/subtitles") == spanish;
            })) return false;
            QSettings().setValue("trackChoices/audio", italian);
            click(item("videoSettings"), .5);
            click(item("audioSettings"), .5);
            if (!until("Audio reopens with the audio choice", [&] {
                return item("lastAudioChoice") && item("lastAudioChoice")->property("text") == "Last choice: Italian";
            }) || !scrollTo(item("rememberVolume"))) return false;
            click(item("rememberVolume"), .02);
            if (!scrollTo(item("rememberAudioChoice"))) return false;
            click(item("rememberAudioChoice"), .02);
            if (!until("Audio saves volume and its own remember switch", [&] {
                QSettings settings;
                return !settings.value("playbackSettings/rememberVolume", true).toBool() &&
                    !settings.value("playbackSettings/rememberAudioChoice", true).toBool() &&
                    settings.value("playbackSettings/rememberSubtitleChoice", true).toBool() &&
                    item("lastAudioChoice")->property("text") == "Last choice: Italian (not in use)";
            }) || !shot("audio-choice-off") || !scrollTo(item("restoreAudioButton")) || !shot("audio-restore")) return false;
            click(item("restoreAudioButton"), .5);
            if (!until("Audio restores its own defaults", [&] {
                QSettings settings;
                return prefs->property("rememberVolume").toBool() && prefs->property("rememberAudioChoice").toBool() &&
                    player.audioPolicy() == "ask" && !settings.contains("trackChoices/audio") &&
                    item("lastAudioChoice")->property("text") == "Last choice: File default"
                    && settings.value("playbackSettings/audioView") == "horizon"
                    && settings.value("playbackSettings/audioColors") == "original"
                    && settings.value("playbackSettings/audioIntensity") == "normal"
                    && settings.value("playbackSettings/crossfade") == 0 && settings.value("playbackSettings/equalizer") == "flat"
                    && !settings.value("playbackSettings/evenLoudness").toBool() && !player.loudness.enabled()
                    && settings.value("playbackSettings/equalizerMids") == 0;
            }) || !until("restoring Audio leaves the subtitle choice alone", [&] {
                return QSettings().value("trackChoices/subtitles") == spanish;
            })) return false;
            {
                // A profile from a version with one switch for both. Preferences changes its player's
                // rendering, so load it with another one.
                QSettings saved;
                for (auto key : {"rememberAudioChoice", "rememberSubtitleChoice"}) saved.remove(QStringLiteral("playbackSettings/") + key);
                saved.setValue("playbackSettings/rememberTrackChoices", false);
                PreviewImages images;
                Playback spare(&images, history, true);
                Preferences moved(spare);
                const bool off = !moved.property("rememberAudioChoice").toBool() && !moved.property("rememberSubtitleChoice").toBool() &&
                    moved.trackSummary(false) == "Spanish";
                saved.remove("playbackSettings/rememberTrackChoices");
                for (auto key : {"rememberAudioChoice", "rememberSubtitleChoice"}) saved.setValue(QStringLiteral("playbackSettings/") + key, true);
                if (!off) {
                    qCritical("FAIL both remember switches start with the value of the old one");
                    return false;
                }
                qInfo("PASS both remember switches start with the value of the old one");
            }
            click(item("subtitleSettings"), .5);
            if (!until("Subtitles shows the preferred language and remembered playback choice", [&] {
                return item("subtitleSizeSlider") && item("subtitleSizeSlider")->isVisible() &&
                    item("subtitleSizeSlider")->property("snapMode") == 0 &&
                    item("languageChoiceInput") && item("languageChoiceInput")->property("currentIndex") == 0 &&
                    item("lastSubtitleChoice") && item("lastSubtitleChoice")->property("text") == "Last choice: Spanish" &&
                    sameCard("languageChoice", "rememberSubtitleChoice") && !item("rememberAudioChoice");
            })) return false;
            click(item("rememberSubtitleChoice"), .02);
            if (!until("Subtitles saves its own remember switch", [&] {
                QSettings settings;
                return !settings.value("playbackSettings/rememberSubtitleChoice", true).toBool() &&
                    settings.value("playbackSettings/rememberAudioChoice", true).toBool() &&
                    item("lastSubtitleChoice")->property("text") == "Last choice: Spanish (not in use)";
            })) return false;
            click(item("rememberSubtitleChoice"), .02);
            click(item("clearSubtitleChoice"), .5);
            if (!until("Subtitles clears its last choice", [&] {
                return QSettings().value("playbackSettings/rememberSubtitleChoice").toBool() && !QSettings().contains("trackChoices/subtitles") &&
                    item("lastSubtitleChoice")->property("text") == "Last choice: File default";
            })) return false;
            {
                auto *card = item("offlineModels");
                auto *scroll = item("settingsScroll");
                if (!card || !scroll) return false;
                const auto control = [&](const char *name) { return visualChild(card, name); };
                auto *model = control("speechModelsChoiceInput");
                auto *extra = control("extraPass");
                if (!until("Subtitles lists the offline models with the extra pass off", [&] {
                    return model && model->property("count").toInt() == 4 && model->property("displayText").toString().contains("Turbo") &&
                           control("downloadModel-turbo") && control("linkModel-turbo") && !control("linkModel-base") &&
                           control("downloadModel-index") && extra && !extra->property("checked").toBool() && !control("linkModel-silero");
                }) || !shot("subtitles")) return false;
                const auto inView = [&](QQuickItem *button) {
                    const auto box = button->mapRectToItem(scroll, button->boundingRect());
                    return button->isVisible() && box.top() >= 0 && box.bottom() <= scroll->height();
                };
                extra->forceActiveFocus(Qt::TabFocusReason);
                if (!until("keyboard reaches the extra pass", [&] { return inView(extra); }) || !shot("local-models")) return false;
                click(extra, .1);
                if (!until("the extra pass asks for its own file", [&] {
                    return QSettings().value("transcription/extraPass").toBool() && control("downloadModel-silero") &&
                           control("downloadModel-silero")->isVisible();
                })) return false;
                click(extra, .1);
                if (!until("turning it off hides the file again", [&] {
                    return !QSettings().value("transcription/extraPass").toBool() && !control("downloadModel-silero");
                })) return false;
                model->forceActiveFocus(Qt::TabFocusReason);
                keyPress(Qt::Key_Up);
                if (!until("changing the default swaps the file actions without downloading", [&] {
                    return QSettings().value("transcription/choice") == "faster" && control("downloadModel-small") &&
                           !control("downloadModel-turbo");
                })) return false;
                keyPress(Qt::Key_Down);
                if (!until("the recommended model can be restored", [&] {
                    return QSettings().value("transcription/choice") == "recommended" && control("linkModel-turbo");
                })) return false;
                auto *reset = item("resetSubtitleAppearance");
                reset->forceActiveFocus(Qt::TabFocusReason);
                if (!until("the keyboard reaches the appearance reset", [&] { return inView(reset); })) return false;
            }
            auto number = [&](const char *key) {
                double value = -1;
                mpv_get_property(player.handle(), key, MPV_FORMAT_DOUBLE, &value);
                return value;
            };
            auto assMode = [&] {
                char *value = mpv_get_property_string(player.handle(), "sub-ass-override");
                const QByteArray mode(value);
                mpv_free(value);
                return mode;
            };
            prefs->setProperty("subtitleSize", 52.);
            prefs->setProperty("subtitleOutline", 4.);
            prefs->setProperty("subtitlePosition", 80.);
            prefs->setProperty("subtitleBackground", .4);
            if (!until("subtitle appearance applies live and keeps ASS styling", [&] {
                const auto outline = prefs->property("supportsBackground").toBool() ? "sub-outline-size" : "sub-border-size";
                return number("sub-font-size") == 52 && number(outline) == 4 &&
                    number("sub-pos") == 80 && assMode() == "no";
            })) return false;
            prefs->setProperty("overrideASS", true);
            if (!until("explicit ASS override", [&] { return assMode() == "force"; })) return false;
            auto *fixes = qobject_cast<SubtitleSync *>(qmlContext(&root)->contextProperty("subtitleSync").value<QObject *>());
            if (!fixes) return false;
            fixes->setSuggestFixes(false);
            fixes->setAutoFix(true);
            qualityPrefs->setSubtitleLanguage(2);
            click(item("resetSubtitleAppearance"), .5);
            if (!until("Reset appearance restores original styles and nothing else", [&] {
                return number("sub-font-size") == 40 && number("sub-pos") == 100 && assMode() == "no" &&
                    qualityPrefs->subtitleLanguage() == 2 && !fixes->suggestsFixes();
            })) return false;
            prefs->setProperty("subtitleSize", 52.);
            prefs->setProperty("rememberSubtitleChoice", false);
            QSettings().setValue("trackChoices/audio", italian);
            QSettings().setValue("trackChoices/subtitles", spanish);
            if (!scrollTo(item("restoreSubtitlesButton")) || !shot("subtitles-restore")) return false;
            click(item("restoreSubtitlesButton"), .5);
            if (!until("Subtitles restores its own defaults and keeps the audio choice", [&] {
                return number("sub-font-size") == 40 && qualityPrefs->subtitleLanguage() == -1 && fixes->suggestsFixes() && !fixes->autoFixes() &&
                    prefs->property("rememberSubtitleChoice").toBool() && !QSettings().contains("trackChoices/subtitles") &&
                    QSettings().value("trackChoices/audio") == italian;
            })) return false;
            QSettings().remove("trackChoices/audio");
            const bool hasFinder = FinderTracking::offered();
            auto *finder = item("finderSettings");
            if (!until("Finder appears only on macOS and KDE", [&] {
                return finder && finder->isVisible() == hasFinder;
            })) return false;
            item("updatesSettings")->forceActiveFocus();
            if (!keyPress(Qt::Key_Down) || !until("Down enters Playback at Video", [&] {
                return popup->property("page").toInt() == 2;
            })) return false;
            if (!keyPress(Qt::Key_Down) || !until("Down selects Audio", [&] {
                return popup->property("page").toInt() == 8;
            })) return false;
            if (!keyPress(Qt::Key_Down) || !until("Down selects Subtitles", [&] {
                return popup->property("page").toInt() == 3;
            })) return false;
            if (!keyPress(Qt::Key_Down) || !until("Down selects the first available integration", [&] {
                return popup->property("page").toInt() == (hasFinder ? 4 : 5);
            })) return false;
            if (!keyPress(Qt::Key_Up) || !until("Up returns to Subtitles", [&] {
                return popup->property("page").toInt() == 3;
            })) return false;
            int index = hasFinder ? 4 : 5;
            for (auto name : {"finder", "online", "tvmaze"}) {
                if (!hasFinder && QByteArray(name) == "finder") continue;
                const QByteArray key = QByteArray(name) + "Settings";
                click(item(key.constData()), .5);
                if (!until("integration page selected", [&] { return popup->property("page").toInt() == index; })
                    || !shot(name)) return false;
                ++index;
            }
            auto *posters = item("tvmaze_posters");
            auto *resolution = item("tvmaze_highResolution");
            if (!posters || !resolution || posters->property("checked").toBool() || resolution->isEnabled()) return false;
            click(posters, .5);
            if (!until("TVmaze poster setting enables resolution control and persists", [&] {
                return resolution->isEnabled() && QSettings().value("tvmaze/options").toMap()["posters"].toBool();
            })) return false;
            click(posters, .5);
            if (!until("disabling TVmaze posters restores offline defaults", [&] {
                return !resolution->isEnabled() && !QSettings().value("tvmaze/options").toMap()["posters"].toBool();
            })) return false;
            if (!keyPress(Qt::Key_W, Qt::ControlModifier) || !until("Close dismisses Settings and keeps the video loaded", [&] {
                return !popup->isVisible() && player.loaded;
            })) return false;
            if (!QMetaObject::invokeMethod(&root, "openAbout") || !until("About opens Updates with the running version", [&] {
                return popup->isVisible() && item("aboutVersion") &&
                    item("aboutVersion")->property("text").toString().contains(QCoreApplication::applicationVersion());
            })) return false;
            click(item("updatesSettings"), .5);
            if (!until("Updates shows automatic checks and a manual check", [&] {
                return item("checkUpdates") && item("automaticUpdates") && item("automaticUpdates")->property("checked").toBool();
            }) || !shot("updates")) return false;
            click(item("showWhatsNew"), .5);
            auto *shipped = root.findChild<QObject *>("settingsWhatsNew");
            if (!shipped || !until("Settings lists every version's notes", [&] {
                return shipped->property("opened").toBool() && shipped->property("releases").toList().size() >= 4;
            }) || !shot("updates-whats-new")) return false;
            if (!keyPress(Qt::Key_Escape) || !until("Escape closes the notes and leaves Settings open", [&] {
                return !shipped->property("visible").toBool() && popup->isVisible();
            })) return false;
            {
                // Headless checks stay offline, so stand in for an update that was found.
                auto *context = qmlContext(&root)->engine()->rootContext();
                auto *updater = context->contextProperty("updater").value<QObject *>();
                const auto count = shipped->property("releases").toList().size();
                SmokeUpdater found(updater);
                found.insert("phase", "available");
                found.insert("available", "9.1.0");
                found.insert("status", "Player 9.1.0 is available (80.0 MB).");
                found.insert("notes", ReleaseNote::rows(ReleaseNote::parse(
                    "## 9.1.0 (2027-02-02)\n\n- Newest\n\n## 9.0.0 (2027-02-01)\n\n- Newer\n")));
                context->setContextProperty("updater", &found);
                const bool offered = until("an available update names its notes", [&] {
                    return item("showWhatsNew")->property("text").toString().contains("9.1.0");
                });
                if (offered) click(item("showWhatsNew"), .5);
                const bool previewed = offered && until("notes for an available update come before the installed ones", [&] {
                    const auto list = shipped->property("releases").toList();
                    return shipped->property("opened").toBool() && list.size() == count + 2
                        && list[0].toMap()["version"] == "9.1.0" && list[1].toMap()["upcoming"].toBool()
                        && !list[2].toMap()["upcoming"].toBool();
                }) && shot("update-notes") && keyPress(Qt::Key_Escape) && until("update notes close", [&] {
                    return !shipped->property("visible").toBool();
                });
                context->setContextProperty("updater", updater);
                if (!previewed) return false;
            }
            click(item("automaticUpdates"), .5);
            if (!until("automatic check opt-out persists", [&] {
                return !QSettings().value("updates/automatic", true).toBool();
            })) return false;
            click(item("checkUpdates"), .5);
            if (!until("headless update check stays offline", [&] {
                return item("updateStatus")->property("text").toString().contains("headless");
            })) return false;
            if (!keyPress(Qt::Key_W, Qt::ControlModifier) || !until("Close dismisses About and keeps the video loaded", [&] {
                return !popup->isVisible() && player.loaded;
            })) return false;
            if (!QMetaObject::invokeMethod(&root, "openSettings")) return false;
            window.resize(660, 360);
            prefs->setProperty("appearance", QVariantMap{{"mode", 1}});
            click(item("audioSettings"), .5);
            if (!until("compact Audio settings open", [&] { return dialog->property("opened").toBool() && item("visualizer_jellyfish"); }) ||
                !shot("audio-compact-top") || !scrollTo(item("visualizer_jellyfish"))) return false;
            if (!until("compact settings fit both visualizer rows and the last integration", [&] {
                auto *last = item("tvmazeSettings");
                auto *hint = item("evenLoudnessHint");
                return last && last->mapToScene({0,last->height()}).y() <= window.height() && visualizerGridFits() &&
                    hint && hint->isVisible() && hint->height() >= 16 && hint->width() > 200;
            }) || !shot("audio-compact")) return false;
            click(item("onlineSettings"), .5);
            if (!until("SubDL has no duplicate language preference", [&] {
                return item("onlineKey") && !item("languageChoiceInput");
            })) return false;
            click(item("subtitleSettings"), .5);
            if (!until("compact subtitle settings show language picker", [&] { return item("languageChoiceInput"); })) return false;
            auto *language = item("languageChoiceInput");
            const auto savedLanguage = language->property("currentIndex");
            click(language, .5);
            auto *languages = language->property("popup").value<QObject *>();
            if (!until("long language menu fits the light compact window", [&] {
                auto *bg = languages ? languages->property("background").value<QQuickItem *>() : nullptr;
                return bg && bg->isVisible() && bg->height() == 200 && bg->mapToScene({}).y() >= 0
                    && bg->mapToScene({bg->width(), bg->height()}).y() <= window.height();
            }) || !shot("languages")) return false;
            keyPress(Qt::Key_Down);
            keyPress(Qt::Key_Escape);
            if (!until("Escape closes only the menu and preserves the selected language", [&] {
                return popup->isVisible() && !languages->property("visible").toBool()
                    && language->property("currentIndex") == savedLanguage;
            })) return false;
            prefs->setProperty("appearance", QVariantMap{{"mode", 2}});
            click(item("appearanceSettings"), .5);
            if (!shot("compact")) return false;
            auto *closer = item("closeSettings");
            const auto onScreen = [&](QQuickItem *control) {
                const auto box = control->mapRectToScene(control->boundingRect());
                return control->isVisible() && box.left() >= 0 && box.top() >= 0 &&
                    box.right() <= window.width() && box.bottom() <= window.height();
            };
            for (const QSize size : {QSize(480, 300), QSize(320, 200)}) {
                window.resize(size);
                click(item("appearanceSettings"), .5);
                for (int i = 0; i < 12 && !item("tvmazeSettings")->property("chosen").toBool(); ++i) keyPress(Qt::Key_Down);
                if (!until("small windows reach every Settings page and the close button", [&] {
                    return item("tvmazeSettings")->property("chosen").toBool() && onScreen(item("tvmazeSettings")) && onScreen(closer);
                }) || !shot(size.width() == 320 ? "settings-smallest" : "settings-small")) return false;
                // The Video page doesn't fit here, so the keyboard has to bring its rows into view.
                for (int i = 0; i < 12 && !item("videoSettings")->property("chosen").toBool(); ++i) keyPress(Qt::Key_Up);
                auto *hints = QGuiApplication::styleHints();
                const auto tabs = hints->tabFocusBehavior();
                hints->setTabFocusBehavior(Qt::TabFocusAllControls);
                const auto breaks = [&] { return window.activeFocusItem() && window.activeFocusItem() == item("autoBreak"); };
                for (int i = 0; i < 60 && !breaks(); ++i) { keyPress(Qt::Key_Tab); processSmokeEvents(); }
                hints->setTabFocusBehavior(tabs);
                if (!until("Tab brings the break setting into view in a small window", [&] {
                    if (!breaks() || !onScreen(item("autoBreak"))) return false;
                    auto *scroll = item("settingsScroll");
                    const auto box = item("autoBreak")->mapRectToItem(scroll, item("autoBreak")->boundingRect());
                    return box.top() >= 0 && box.bottom() <= scroll->height();
                }) || !shot(size.width() == 320 ? "breaks-smallest" : "breaks-small")) return false;
                for (const bool on : {true, false}) {
                    keyPress(Qt::Key_Space);
                    if (!until("Space switches the break setting", [&] { return QSettings().value("segments/break").toBool() == on; })) return false;
                }
            }
            window.resize(previousSize);
            frame();
            click(closer, .5);
            if (!until("the close button returns focus to the video", [&] {
                return !popup->isVisible() && video->hasActiveFocus();
            })) return false;
            {
                // A click outside closes Settings, except while the open page holds something unsaved.
                const auto clickOutside = [&] {
                    const QPointF point(4, window.height() / 2.);
                    mouse(point, QEvent::MouseButtonPress, Qt::LeftButton);
                    mouse(point, QEvent::MouseButtonRelease, Qt::NoButton);
                };
                const auto staysOpen = [&](const char *name, auto kept) {
                    clickOutside();
                    // Longer than the closing transition.
                    QElapsedTimer settling;
                    settling.start();
                    while (settling.elapsed() < 400) { processSmokeEvents(); frame(); }
                    if (popup->isVisible() && dialog->property("opened").toBool() && kept()) { qInfo("PASS %s", name); return true; }
                    qCritical("FAIL %s", name);
                    return false;
                };
                if (!QMetaObject::invokeMethod(&root, "openSettings")) return false;
                click(item("appearanceSettings"), .5);
                if (!until("Settings reopens with room around it", [&] {
                    return dialog->property("opened").toBool() && !dialog->property("filled").toBool() && item("duplicateTheme");
                })) return false;
                click(item("duplicateTheme"), .5);
                if (!until("a theme draft opens", [&] { return item("themeName") != nullptr; })) return false;
                if (!staysOpen("a click outside keeps Settings and the theme draft", [&] { return item("themeName") != nullptr; })) return false;
                click(item("cancelTheme"), .5);
                click(item("subtitleSettings"), .5);
                if (!until("the subtitle font field shows", [&] { return item("subtitleFont") != nullptr; })) return false;
                item("subtitleFont")->setProperty("text", "Helvetica Neue");
                if (!staysOpen("a click outside keeps a subtitle font that isn't applied yet", [&] {
                    return item("subtitleFont")->property("text") == "Helvetica Neue";
                })) return false;
                {
                    // Quitting keeps a typed font only when one has that whole name. Half a name is dropped.
                    const auto font = prefs->property("subtitleFont").toString();
                    QString other;
                    for (const auto &family : QFontDatabase::families())
                        if (family.size() > 4 && family.compare(font, Qt::CaseInsensitive)) { other = family; break; }
                    const auto half = other.left(other.size() / 2);
                    if (other.isEmpty() || QFontDatabase::families().contains(half, Qt::CaseInsensitive)) {
                        qCritical("FAIL there is a font to type in the smoke test");
                        return false;
                    }
                    item("subtitleFont")->setProperty("text", half);
                    QMetaObject::invokeMethod(&root, "keepTypedSettings");
                    if (!until("quitting drops half a font name", [&] {
                        return prefs->property("subtitleFont") == font && item("subtitleFont")->property("text") == font;
                    })) return false;
                    item("subtitleFont")->setProperty("text", other);
                    QMetaObject::invokeMethod(&root, "keepTypedSettings");
                    if (!until("quitting keeps a typed font that exists", [&] {
                        return prefs->property("subtitleFont") == other && QSettings().value("playbackSettings/subtitleFont") == other;
                    })) return false;
                    prefs->setProperty("subtitleFont", font);
                }
                item("subtitleFont")->setProperty("text", prefs->property("subtitleFont"));
                click(item("onlineSettings"), .5);
                if (!until("the API key field shows", [&] { return item("onlineKey") != nullptr; })) return false;
                item("onlineKey")->setProperty("text", "typed key");
                if (!staysOpen("a click outside keeps a typed API key", [&] {
                    return item("onlineKey")->property("text") == "typed key";
                })) return false;
                item("onlineKey")->setProperty("text", QString());
                clickOutside();
                if (!until("a click outside closes Settings and returns focus to the video", [&] {
                    return !popup->isVisible() && video->hasActiveFocus();
                })) return false;
            }
            QMetaObject::invokeMethod(&root, "toggleFullscreen");
            if (!until("fullscreen before opening Settings", [&] { return root.property("fullscreen").toBool(); })) return false;
            if (!QMetaObject::invokeMethod(&root, "openSettings")) return false;
            if (!until("Settings opens inside the fullscreen player", [&] {
                return dialog->property("opened").toBool() && closer->window() == &window && onScreen(closer) &&
                    root.property("fullscreen").toBool() && root.property("modalOpen").toBool();
            }) || !shot("settings-fullscreen")) return false;
            keyPress(Qt::Key_Escape);
            if (!until("Escape closes Settings and stays in fullscreen", [&] {
                return !popup->isVisible() && root.property("fullscreen").toBool();
            })) return false;
            QMetaObject::invokeMethod(&root, "toggleFullscreen");
            if (!until("fullscreen ends after Settings", [&] { return !root.property("fullscreen").toBool(); })) return false;
            QMetaObject::invokeMethod(&root, "toggleCompact");
            if (!until("PiP before opening Settings", [&] { return root.property("compact").toBool(); })) return false;
            if (!QMetaObject::invokeMethod(&root, "openSettings")) return false;
            if (!until("Settings opens in its own window and leaves PiP alone", [&] {
                return popup->isVisible() && popup->property("windowed").toBool() && closer->window() != &window &&
                    !dialog->property("visible").toBool() && root.property("compact").toBool() && !root.property("modalOpen").toBool();
            })) return false;
            QMetaObject::invokeMethod(popup, "close");
            if (!until("closing Settings keeps PiP", [&] { return !popup->isVisible() && root.property("compact").toBool(); })) return false;
            if (!QMetaObject::invokeMethod(&root, "openSettings")) return false;
            popup->setProperty("page", 0);
            if (!until("the Settings window shows a page", [&] { return item("editTheme") != nullptr; })) return false;
            const QPointer<QQuickItem> edited = item("editTheme");
            QMetaObject::invokeMethod(&root, "toggleFullscreen");
            if (!until("going fullscreen moves the Settings window into the player", [&] {
                return root.property("fullscreen").toBool() && dialog->property("opened").toBool() &&
                    !popup->property("windowed").toBool() && closer->window() == &window && onScreen(closer);
            })) return false;
            if (!edited || edited->window() != &window || edited != item("editTheme")) {
                qCritical("FAIL moving Settings into the player keeps the open page and its unsaved changes");
                return false;
            }
            qInfo("PASS moving Settings into the player keeps the open page and its unsaved changes");
            keyPress(Qt::Key_Escape);
            if (!until("Settings closes after moving into the player", [&] { return !popup->isVisible(); })) return false;
            QMetaObject::invokeMethod(&root, "toggleFullscreen");
            if (!until("fullscreen ends after the moved Settings", [&] { return !root.property("fullscreen").toBool(); })) return false;
            window.resize(previousSize);
            frame();
        }
