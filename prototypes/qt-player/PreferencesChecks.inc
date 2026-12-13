        {
            auto *prefs = qmlContext(&root)->contextProperty("prefs").value<QObject *>();
            auto *popup = item("settingsWindow");
            if (!prefs || !popup) return false;
            const auto previousSize = window.size();
            window.resize(880, 780);
            prefs->setProperty("appearance", QVariantMap{{"mode", 2}});
            if (!QMetaObject::invokeMethod(popup, "open")) return false;
            auto shot = [&](const char *name) {
                QCoreApplication::processEvents();
                frame();
                QCoreApplication::processEvents();
                return output.isEmpty() || capture().save(output + "." + name + ".png");
            };
            if (!until("settings opens to appearance", [&] {
                return popup->isVisible() && item("editTheme") && item("editTheme")->isVisible();
            }) || !shot("appearance")) return false;
            auto *style = qmlContext(&root)->contextProperty("ui").value<QObject *>();
            if (!until("red accent uses white labels", [&] {
                return style && style->property("accentInk").value<QColor>() == QColor(Qt::white);
            })) return false;
            prefs->setProperty("appearance", QVariantMap{{"mode", 1}});
            if (!until("light palette keeps the selected theme", [&] {
                return style->property("background").value<QColor>() == QColor("#f0f1f3");
            }) || !shot("light")) return false;
            prefs->setProperty("appearance", QVariantMap{{"mode", 2}});
            click(item("duplicateTheme"), .5);
            if (!until("duplicate opens isolated theme draft", [&] { return item("cancelTheme") != nullptr; })) return false;
            click(item("cancelTheme"), .5);
            if (!until("cancel preserves selected theme", [&] {
                return item("editTheme")->isVisible() && !prefs->property("appearance").toMap().contains("custom");
            })) return false;
            click(item("duplicateTheme"), .5);
            frame();
            click(item("saveTheme"), .5);
            if (!until("save selects a persistent paired palette", [&] {
                const auto saved = QSettings().value("playbackSettings/appearance").toMap();
                return saved["selected"].toInt() == 5 && saved["custom"].toList().size() == 3;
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
            prefs->setProperty("controller", QVariantMap{{"size", 0}, {"thickness", 5}, {"time", 1},
                {"volume", false}, {"audio", false}, {"cc", false}, {"full", false}});
            if (!shot("controller")) return false;
            click(item("resetLayout"), .5);
            if (!until("layout reset restores visible buttons", [&] {
                return rail->height() == 48 && rail->findChild<QQuickItem *>("previous")->isVisible();
            })) return false;
            click(item("playbackSettings"), .5);
            if (!until("settings opens playback controls", [&] {
                return item("timelinePreviews") && item("timelinePreviews")->isVisible();
            }) || !shot("playback")) return false;
            prefs->setProperty("quality", 1);
            auto scale = [&] {
                char *value = mpv_get_property_string(player.handle(), "scale");
                const QByteArray name(value);
                mpv_free(value);
                return name;
            };
            if (!until("efficient rendering profile", [&] { return scale() == "bilinear"; })) return false;
            prefs->setProperty("quality", 2);
            if (!until("high quality rendering profile", [&] { return scale() == "lanczos"; })) return false;
            click(item("timelinePreviews"), .5);
            if (!until("preview setting switches off", [&] { return !prefs->property("previews").toBool(); })) return false;
            auto *flick = item("settingsScroll")->property("contentItem").value<QQuickItem *>();
            if (!flick) return false;
            flick->setProperty("contentY", flick->property("contentHeight").toReal() - flick->height());
            frame();
            click(item("autoIntro"), .5);
            if (!until("intro preference is saved", [&] {
                return QSettings().value("segments/intro").toBool();
            })) return false;
            click(item("resetSettings"), .5);
            if (!until("playback reset restores previews and ask", [&] {
                return prefs->property("previews").toBool() && player.policy() == "ask" && !QSettings().value("segments/intro").toBool();
            })) return false;
            click(item("subtitleSettings"), .5);
            if (!until("subtitle settings opens", [&] {
                return item("subtitleSizeSlider") && item("subtitleSizeSlider")->isVisible();
            })) return false;
            if (!shot("subtitles")) return false;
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
            click(item("resetSubtitles"), .5);
            if (!until("subtitle reset restores original styles", [&] {
                return number("sub-font-size") == 40 && number("sub-pos") == 100 && assMode() == "no";
            })) return false;
#ifdef Q_OS_MACOS
            constexpr bool hasFinder = true;
#else
            constexpr bool hasFinder = false;
#endif
            auto *finder = item("finderSettings");
            if (!until("Finder appears only on macOS", [&] {
                return finder && finder->isVisible() == hasFinder;
            })) return false;
            item("subtitleSettings")->forceActiveFocus();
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
            window.resize(660, 360);
            click(item("appearanceSettings"), .5);
            if (!shot("compact")) return false;
            QMetaObject::invokeMethod(popup, "close");
            window.resize(previousSize);
            frame();
        }
