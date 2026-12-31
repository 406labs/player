        {
            // The picture in the system's media controls, with a stand-in for the system that keeps what Player publishes.
            struct System final : DesktopMediaBackend {
                DesktopMediaState &state;
                explicit System(DesktopMediaState &state) : state(state) {}
                bool showsArtwork() const override { return true; }
                void publish(const DesktopMediaState &published, bool) override { state = published; }
            };
            DesktopMediaState state;
            DesktopMedia media(player, window, [&](DesktopMedia &, QWindow &) { return std::make_unique<System>(state); });
            // The video is red at the top, and the song has an orange cover.
            const auto song = QFileInfo(originalFile).dir().filePath("Music/Tagged.mp3");
            const auto green = [&] {
                const auto &picture = state.artwork;
                const auto color = picture.isNull() ? QColor() : picture.pixelColor(picture.width() / 8, picture.height() / 8);
                return color.red() > 200 && color.blue() < 60 ? color.green() : -1;
            };
            const auto red = [&] { return green() >= 0 && green() < 60; };
            const auto orange = [&] { return green() > 130 && green() < 200; };
            player.open(originalFile);
            if (!until("the media controls have a picture of the video", [&] { return state.loaded && state.path == originalFile && red(); }))
                return false;
            // The song opens while FFmpeg may still read a picture of the video.
            player.showHistory();
            if (!until("History has no picture", [&] { return !state.loaded && state.artwork.isNull(); })) return false;
            player.open(originalFile);
            if (!until("the video is open again", [&] { return state.loaded && state.path == originalFile; })) return false;
            player.open(song);
            bool wrong = false;
            if (!until("the next file gets its own picture", [&] {
                wrong |= state.path == song && red();
                return state.loaded && state.path == song && orange();
            })) return false;
            if (wrong) { qCritical("FAIL the next file never shows the last one's picture"); return false; }
            player.showHistory();
            if (!until("the picture goes when the file closes", [&] { return !state.loaded && state.artwork.isNull(); })) return false;
        }
