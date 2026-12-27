        {
            // A held key or a drag changes a setting many times. The file is written once, after the last change.
            auto *prefs = qmlContext(&root)->contextProperty("prefs").value<QObject *>();
            const auto path = QSettings().fileName();
            // A new QSettings would save the waiting changes, so read the file itself.
            const auto contents = [&] {
                QFile file(path);
                return file.open(QIODevice::ReadOnly) ? file.readAll().replace("\r\n", "\n") : QByteArray();
            };
            const auto saved = [&](const QByteArray &line) { return contents().contains('\n' + line + '\n'); };
            const auto savesOnce = [&](const char *name, const QByteArray &line, const auto &change) {
                QSettings().sync();
                auto before = contents();
                int writes = 0;
                for (int step = 1; step <= 10; ++step) {
                    change(step);
                    // Qt saves its settings when it handles this event. No timer runs in between.
                    QCoreApplication::sendPostedEvents(nullptr, QEvent::UpdateRequest);
                    const auto now = contents();
                    writes += now != before;
                    before = now;
                }
                if (writes) { qCritical() << "FAIL" << name << "wrote the settings file during the changes" << writes; return false; }
                return until(name, [&] { return saved(line); });
            };
            const int usual = player.volume();
            const auto size = prefs->property("subtitleSize");
            const auto equalizer = prefs->property("equalizer");
            const auto bands = prefs->property("customBands").toList();
            if (!savesOnce("ten volume steps save once", "volume=30", [&](int step) { player.setVolume(20 + step); })) return false;
            // Drags happen with their page open, and the page must not save early by reading the settings again.
            if (!QMetaObject::invokeMethod(&root, "openSettings")) return false;
            click(item("subtitleSettings"), .5);
            if (!until("Subtitles opens for the save checks", [&] { return item("subtitleSizeSlider") && item("subtitleSizeSlider")->isVisible(); }) ||
                !savesOnce("ten subtitle size steps save once", "subtitleSize=30", [&](int step) { prefs->setProperty("subtitleSize", 20 + step); })) return false;
            click(item("audioSettings"), .5);
            if (!until("Audio opens for the save checks", [&] { return item("rememberAudioChoice") && item("rememberAudioChoice")->isVisible(); }) ||
                !savesOnce("ten equalizer steps save once", "equalizerMids=10", [&](int step) {
                    QMetaObject::invokeMethod(prefs, "setCustomBand", Q_ARG(int, 2), Q_ARG(int, step));
                })) return false;
            // Turning the setting off keeps the volume that was still waiting, and nothing after it.
            player.setVolume(31);
            prefs->setProperty("rememberVolume", false);
            player.setVolume(32);
            if (!until("the last remembered volume is saved with the setting off", [&] {
                return saved("rememberVolume=false") && saved("volume=31");
            })) return false;
            prefs->setProperty("rememberVolume", true);
            prefs->setProperty("subtitleSize", size);
            QMetaObject::invokeMethod(prefs, "setCustomBand", Q_ARG(int, 2), Q_ARG(int, bands[2].toInt()));
            prefs->setProperty("equalizer", equalizer);
            player.setVolume(usual);
            click(item("closeSettings"), .5);
            if (!until("Settings closes after the save checks", [&] { return !item("settingsWindow")->isVisible(); })) return false;
        }
