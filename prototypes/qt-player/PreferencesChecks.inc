        {
            auto *prefs = qmlContext(&root)->contextProperty("prefs").value<QObject *>();
            auto *popup = root.findChild<QObject *>("settingsPopup");
            if (!prefs || !popup || !QMetaObject::invokeMethod(popup, "open")) return false;
            if (!until("settings opens with playback controls", [&] {
                return popup->property("visible").toBool() && item("timelinePreviews") &&
                    item("timelinePreviews")->isVisible();
            })) return false;
            click(item("timelinePreviews"), .5);
            if (!until("preview setting switches off", [&] { return !prefs->property("previews").toBool(); })) return false;
            click(item("resetSettings"), .5);
            if (!until("playback reset restores previews and ask", [&] {
                return prefs->property("previews").toBool() && player.policy() == "ask";
            })) return false;
            click(item("subtitleSettings"), .5);
            if (!until("subtitle settings opens", [&] {
                return item("subtitleSizeSlider") && item("subtitleSizeSlider")->isVisible();
            })) return false;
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
            click(item("resetSettings"), .5);
            if (!until("subtitle reset restores original styles", [&] {
                return number("sub-font-size") == 40 && number("sub-pos") == 100 && assMode() == "no";
            })) return false;
            QMetaObject::invokeMethod(popup, "close");
        }
