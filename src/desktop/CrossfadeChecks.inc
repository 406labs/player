        {
            // Steady tones, so a track is never silent on its own.
            const QDir music(QFileInfo(originalFile).dir().filePath("Blend"));
            auto *prefs = qmlContext(&root)->contextProperty("prefs").value<QObject *>();
            const auto text = [](mpv_handle *mpv, const char *name) {
                char *value = mpv_get_property_string(mpv, name);
                const QByteArray copy(value);
                mpv_free(value);
                return copy;
            };
            const auto time = [](mpv_handle *mpv) {
                double value = -1;
                mpv_get_property(mpv, "time-pos", MPV_FORMAT_DOUBLE, &value);
                return value;
            };
            const auto everywhere = [&](const QList<mpv_handle *> &players, const char *name, const QByteArray &value) {
                return std::all_of(players.begin(), players.end(), [&](mpv_handle *mpv) { return text(mpv, name).contains(value); });
            };
            const auto sounding = [&] {
                int count = 0;
                for (auto *mpv : player.handles()) count += text(mpv, "idle-active") == "no" && text(mpv, "pause") == "no";
                return count;
            };
            const auto play = [&](const char *name, double from) {
                player.openAt(music.filePath(name), from);
                return until("a track for crossfade plays", [&] {
                    return player.loaded && player.title == QFileInfo(name).fileName() && player.position > from && player.position < from + 3;
                });
            };
            // The next track takes over while the previous one is still heard.
            const auto blends = [&](const char *name) {
                return until("the next track takes over before the last one ends", [&] {
                    return player.loaded && player.title == name && player.audibleHandles().size() == 2;
                });
            };
            const auto alone = [&](const char *name) {
                return until(name, [&] {
                    return player.audibleHandles().size() == 1 && sounding() == 1 && !text(player.handle(), "af").contains("fadein");
                });
            };
            if (player.handles().size() != 1) { qCritical("FAIL without crossfade there is one player"); return false; }
            player.setAudioPolicy("ask");
            // A blend takes up to half of what is played of a track, so starting near its end makes a short one.
            prefs->setProperty("crossfade", 4);
            if (!play("1 First.flac", 17) || !until("without Always load next a track plays to its end and Player asks", [&] {
                return player.nextFile == "2 Second.flac" && player.position == player.duration;
            })) return false;
            if (player.handles().size() != 1) { qCritical("FAIL asking prepares no track"); return false; }

            player.setAudioPolicy("always");
            // Going back from near the end makes room for a full blend.
            player.setSpeed(.998);
            if (!play("1 First.flac", 16)) return false;
            player.seek(12);
            if (!blends("2 Second.flac")) return false;
            player.togglePause();
            const auto both = player.audibleHandles();
            const double ending = time(both[1]), starting = time(both[0]);
            if (!until("pausing a blend stops both tracks", [&] { return everywhere(both, "pause", "yes") && sounding() == 0; })) return false;
            if (!until("both tracks inherit the session speed", [&] { return everywhere(both, "speed", "0.998"); })) return false;
            player.setSpeed(1.001);
            if (!until("a fine speed change reaches both tracks", [&] { return everywhere(both, "speed", "1.001"); })) return false;
            player.setSpeed(1);
            if (ending < 15.5 || ending > 17.5 || starting > 2 || player.hasVideo || !PlaybackStore().load(music.filePath("1 First.flac")).watched()) {
                qCritical() << "FAIL the next track starts as the last four seconds begin" << ending << starting;
                return false;
            }
            QElapsedTimer still;
            still.start();
            if (!until("both tracks hold still while paused", [&] { return still.elapsed() > 400; })) return false;
            if (time(both[0]) > starting + .3 || time(both[1]) > ending + .3) { qCritical("FAIL a paused blend advanced"); return false; }
            const int usual = player.volume();
            player.setVolume(40);
            prefs->setProperty("equalizer", "night");
            if (!until("volume and the equalizer reach both tracks while paused", [&] {
                return everywhere(both, "volume", "40") && everywhere(both, "af", "@equalizer");
            })) return false;
            player.togglePause();
            if (!until("Night mode compresses both tracks in a blend", [&] { return sounding() == 2 && player.soundPlaying(AudioEqualizer::preset("night")); })) return false;
            prefs->setProperty("equalizer", "bass");
            if (!until("a new preset reaches both tracks", [&] { return sounding() == 2 && player.soundPlaying(AudioEqualizer::preset("bass")); })) return false;
            if (!until("resuming continues both tracks", [&] { return sounding() == 2 && time(both[1]) > ending + .5; }) ||
                !alone("the previous track stops at its end")) return false;
            if (player.title != "2 Second.flac" || player.paused || player.position < 3) { qCritical() << "FAIL the next track keeps playing" << player.position; return false; }

            // A fade in silences everything before its start, so it can't stay after the blend.
            player.seek(8);
            if (!until("the second track stops partway", [&] { return player.position > 8.1; })) return false;
            if (!play("1 First.flac", 15) || !blends("2 Second.flac")) return false;
            if (player.position < 7.5 || player.position > 11) { qCritical() << "FAIL a blend resumes a saved position" << player.position; return false; }
            player.seek(3);
            if (!alone("a seek leaves only the new track, without its fade") || !until("the new track plays from before its saved position", [&] {
                return player.position > 3.2 && player.position < 6 && !player.paused;
            })) return false;

            // Shortening the crossfade removes the fade out made for the longer one right away. While paused, nothing else does.
            if (!play("1 First.flac", 7) || !until("a fade out is ready well before the end", [&] {
                return text(player.handle(), "af").contains("fadeout");
            })) return false;
            player.togglePause();
            prefs->setProperty("crossfade", 1);
            if (!until("a shorter crossfade removes the longer fade out at once", [&] {
                return !text(player.handle(), "af").contains("fadeout");
            })) return false;
            prefs->setProperty("crossfade", 4);

            if (!play("1 First.flac", 12)) return false;
            if (!until("the next track waits with the current sound settings", [&] {
                return player.handles().size() > 1 && text(player.handle(), "af").contains("fadeout");
            })) return false;
            player.setVolume(95);
            prefs->setProperty("equalizer", "vocal");
            if (!until("a change before the blend reaches the waiting track", [&] {
                int ready = 0;
                // The playing track changes its levels live, which its filter text doesn't show.
                for (auto *mpv : player.handles())
                    ready += text(mpv, "volume").startsWith("95") && text(mpv, "af").contains("curve=tri") &&
                        (mpv == player.handle() || text(mpv, "af").contains("f=3500:t=o:w=2:g=4"));
                return ready == 2;
            })) return false;
            player.setVolume(80);
            prefs->setProperty("equalizer", "flat");
            player.seek(17.6);
            if (!blends("2 Second.flac")) return false;
            {
                // Equal-power fades that are already playing must not add up to more than full level.
                const auto mixing = player.audibleHandles();
                if (!everywhere(mixing, "af", "curve=qsin")) { qCritical("FAIL a blend at 80 percent uses equal-power fades"); return false; }
                player.setVolume(100);
                if (!until("raising the volume during a blend makes both fades linear", [&] {
                    return everywhere(mixing, "af", "curve=tri");
                })) return false;
                // An equalizer installed mid-blend goes ahead of the fades, so each limiter keeps its track
                // below full level before the two are added together.
                prefs->setProperty("equalizer", "bass");
                if (!until("an equalizer enabled during a blend sits before both fades", [&] {
                    return std::all_of(mixing.begin(), mixing.end(), [&](mpv_handle *mpv) {
                        const auto chain = text(mpv, "af");
                        const auto eq = chain.indexOf("equalizer@band0"), fade = chain.indexOf("afade");
                        return eq >= 0 && fade > eq && chain.contains("curve=tri");
                    });
                })) return false;
                prefs->setProperty("equalizer", "flat");
                player.setVolume(usual);
            }
            auto *clipEditor = qobject_cast<ClipExport *>(qmlContext(&root)->contextProperty("clips").value<QObject *>());
            clipEditor->toggle();
            if (!until("the clip editor pauses a blend", [&] { return clipEditor->isEditing() && sounding() == 0; })) return false;
            clipEditor->toggle();

            // Four-second tracks blend for half their length, and the third loads while two are heard.
            int most = 0;
            const auto count = [&] {
                // A stopped player takes a moment to go idle.
                QElapsedTimer stopping;
                stopping.start();
                while (sounding() > 2 && stopping.elapsed() < 300) QThread::msleep(5);
                most = qMax(most, sounding());
            };
            if (!play("Short/1.flac", 0)) return false;
            for (const char *name : {"2.flac", "3.flac"})
                if (!until("short tracks blend one after another", [&] {
                    count();
                    return player.title == name && player.audibleHandles().size() == 2;
                })) return false;
            if (!until("the last short track plays alone", [&] {
                count();
                return player.audibleHandles().size() == 1 && player.title == "3.flac";
            })) return false;
            if (most != 2) { qCritical() << "FAIL never more than two tracks at once" << most; return false; }

            if (!play("1 First.flac", 15) || !blends("2 Second.flac")) return false;
            player.open(originalFile);
            if (!until("a video stops both tracks and draws in the first player", [&] {
                return player.loaded && player.hasVideo && player.handle() == player.videoHandle() && sounding() == 1 && orientedVideo();
            })) return false;
            auto *shell = qmlContext(&root)->contextProperty("shell").value<QObject *>();
            if (!play("1 First.flac", 15)) return false;
            QMetaObject::invokeMethod(shell, "toggleCompact");
            if (!blends("2 Second.flac") || !until("the mini player stays open through a blend and shows the new track", [&] {
                return player.audibleHandles().size() == 1 && shell->property("miniPlayer").toBool() && item("miniPlay")->isVisible() &&
                    item("audioTitle")->property("text") == "2 Second";
            })) return false;
            QMetaObject::invokeMethod(shell, "toggleCompact");
            if (!play("1 First.flac", 15) || !blends("2 Second.flac")) return false;
            player.showHistory();
            if (!until("History stops both tracks", [&] { return everywhere(player.handles(), "idle-active", "yes"); })) return false;

            // A file that can't blend leaves the current track alone. From 4 of 8 seconds, a blend would start at 6.
            for (const char *folder : {"Broken", "Hidden", "Cut"}) {
                if (!play(qPrintable(QString(folder) + "/1.flac"), 4)) return false;
                if (!until("a track keeps its full level when the next one can't blend", [&] {
                    return player.position > 6.4 && player.title == "1.flac" && sounding() == 1 && !text(player.handle(), "af").contains("fade");
                })) return false;
            }
            if (!play("Languages/1.m4a", 4)) return false;
            const auto language = [&] {
                for (const auto &track : std::as_const(player.audioTracks))
                    if (track.toMap()["selected"].toBool()) return track.toMap()["lang"].toString();
                return QString();
            };
            player.chooseTrack(true, player.audioTracks.first().toMap()["trackId"].toInt());
            if (!until("the next track waits in the first language", [&] { return text(player.handle(), "af").contains("fadeout"); })) return false;
            player.chooseTrack(true, player.audioTracks.last().toMap()["trackId"].toInt());
            const auto chosen = language();
            if (!blends("2.m4a") || language() != chosen || chosen.isEmpty()) {
                qCritical() << "FAIL a language chosen before a blend carries into it" << chosen << language();
                return false;
            }
            qInfo("PASS a language chosen before a blend carries into it");
            if (!play("Gone/1.flac", 3) || !until("the track after it waits", [&] { return text(player.handle(), "af").contains("fadeout"); })) return false;
            // Windows keeps an open file from being removed.
            bool changed = false;
            if (QFile::remove(music.filePath("Gone/2.flac")) && !until("a track keeps playing when the next one disappears", [&] {
                // The first track can come round again after the next one.
                changed |= player.title != "1.flac";
                return !changed && player.position > 6 && player.loaded && sounding() == 1 && !text(player.handle(), "af").contains("fade");
            })) return false;
            {
                // A loop keeps the next track away, even while only its start is marked.
                auto &loop = player.abLoop;
                const auto single = [&] {
                    return player.title == "1 First.flac" && player.audibleHandles().size() == 1 && sounding() == 1 &&
                        !text(player.handle(), "af").contains("fade");
                };
                if (!play("1 First.flac", 16) || !loopKey() || !loop.pending()) return false;
                player.seek(17.6);
                // On a busy computer the last look can come after the end, where the track waits paused.
                const auto waits = [&] {
                    return player.paused && player.position > player.duration - .1 && player.title == "1 First.flac" &&
                        player.audibleHandles().size() == 1 && !text(player.handle(), "af").contains("fade");
                };
                if (!until("a loop start marked near the end of a track holds off the blend", [&] {
                    return loop.pending() && player.position > 19.4 && (single() || waits());
                })) return false;
                if (!loopKey() || !loop.looping()) return false;
                if (player.paused) player.togglePause();
                double last = player.position;
                int returns = 0;
                bool alone = true;
                if (!until("a loop to the end of a track repeats at full level without the next track", [&] {
                    alone = alone && single();
                    if (player.position < last - 2) ++returns;
                    last = player.position;
                    // The second L already went back to the start once.
                    return returns >= 1;
                }) || !alone) {
                    qCritical() << "FAIL another track joined the loop" << returns << player.title << player.audibleHandles().size()
                                << sounding() << text(player.handle(), "af");
                    return false;
                }
                loopKey();
            }
            {
                // mpv first estimates this MP3 at about 13 of its 30 seconds. The blend waits for the real end.
                // Playback starts before the estimated end, where a blend placed by it would begin.
                prefs->setProperty("crossfade", 4);
                player.openAt(music.filePath("Estimated/1 Jingle.mp3"), 8);
                if (!until("an MP3 without a stored length plays", [&] {
                    return player.loaded && player.title == "1 Jingle.mp3" && player.position > 8;
                })) return false;
                double before = 0;
                // The estimate puts the start at about 9 s. Once past it, go on to the real end.
                if (!until("an estimated length starts no blend", [&] {
                    return player.title != "1 Jingle.mp3" || player.position > 11;
                }) || player.title != "1 Jingle.mp3") { qCritical() << "FAIL the blend started by an estimated length" << player.title; return false; }
                player.seek(24);
                if (!until("the blend after an estimated length starts near the real end", [&] {
                    if (player.title == "1 Jingle.mp3") before = player.position;
                    return player.title == "2 Next.flac";
                })) return false;
                if (before < 25 || before > 27.5) {
                    qCritical() << "FAIL the blend didn't start by the real end, but at" << before;
                    return false;
                }
                qInfo() << "PASS the blend after an estimated length starts near the real end at" << before;
                player.togglePause();
            }
            {
                // Saved positions past the first estimate, and past the end of a file that became shorter.
                const auto jingle = music.filePath("Estimated/1 Jingle.mp3");
                const auto leave = [&](double position, double duration) {
                    PlaybackStore store;
                    auto record = store.load(jingle);
                    record.updateProgress(position, duration);
                    return store.save(jingle, record);
                };
                const auto starts = [&](const char *name, double from) {
                    double first = -1;
                    if (!until(name, [&] {
                        if (player.loaded && player.title == "1 Jingle.mp3" && !player.paused && first < 0 && time(player.handle()) > from + .2)
                            first = player.position;
                        return first >= 0 || player.title == "2 Next.flac";
                    })) return false;
                    if (first >= from && first < from + 3 && player.duration > first) return true;
                    qCritical() << "FAIL" << name << "at" << first << "of" << player.duration << player.title;
                    return false;
                };
                const auto away = [&] {
                    player.openAt(music.filePath("Estimated/2 Next.flac"), 1);
                    return until("another track plays", [&] { return player.loaded && player.title == "2 Next.flac" && player.position > 1; });
                };
                if (!leave(20, 30)) return false;
                player.open(jingle);
                if (!starts("an MP3 resumes past its first estimated length", 20)) return false;
                if (!away() || PlaybackStore().load(jingle).resumePosition() < 20) {
                    qCritical() << "FAIL leaving soon after that keeps the position" << PlaybackStore().load(jingle).position;
                    return false;
                }
                if (!leave(2, 13)) return false;
                player.openAt(jingle, 22);
                if (!starts("an MP3 opens at a time past its estimated and saved lengths", 22) || !away() || !leave(28, 30)) return false;
                player.open(jingle);
                if (!starts("an MP3 left at its end starts over", 0) || !away() || !leave(40, 60)) return false;
                player.open(jingle);
                if (!starts("an MP3 that became shorter than its saved position starts over", 0) || !away() || !leave(20, 30)) return false;
                player.openAt(music.filePath("Estimated/0 Before.flac"), 5);
                if (!until("the track before an estimated one plays", [&] { return player.loaded && player.title == "0 Before.flac"; }) ||
                    !starts("a blend resumes past the next track's first estimated length", 20)) return false;
                player.togglePause();
            }
            player.setAudioPolicy("ask");
            prefs->setProperty("crossfade", 0);
        }
