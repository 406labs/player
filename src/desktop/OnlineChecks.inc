        {
            auto *service = qobject_cast<OnlineSubtitles *>(qmlContext(&root)->contextProperty("onlineSubs").value<QObject *>());
            if (!visitPage("openDownloads", "onlinePanel")) return false;
            auto *panel = root.findChild<QObject *>("onlinePanel");
            auto *settings = item("settingsWindow");
            if (!service || !panel || !settings) return false;
            OnlineSubtitlesFixture fixture(*service);
            if (!fixture.directory.isValid()) return false;
            const auto previousSize = window.size();
            window.resize(880, 780);
            const auto faded = [&] {
                for (auto *part = item("saveBesideMedia"); part; part = part->parentItem())
                    if (part->opacity() < 1) return false;
                return true;
            };
            const auto shot = [&](const char *name) {
                if (output.isEmpty()) return;
                processSmokeEvents();
                frame();
                processSmokeEvents();
                capture().save(output + "." + name + ".png");
            };

            // An upgrade deletes the OpenSubtitles key once, waits quietly while the store is locked, and keeps other settings.
            const auto oldKey = QStringLiteral("openSubtitles/credentialStored");
            QSettings done;
            SubtitleStore::setTidied(done);
            fixture.launch();
            done.setValue(oldKey, true);
            fixture.lock(true);
            fixture.launch();
            if (!until("a locked store keeps the old key for the next launch, without a word", [&] {
                return fixture.attempts() == 1 && QSettings().value(oldKey).toBool() && !service->busy() && service->message().isEmpty() && service->status().isEmpty();
            })) return false;
            fixture.lock(false);
            fixture.launch();
            if (!until("the next launch deletes the old key", [&] { return !QSettings().contains(oldKey) && fixture.attempts() == 2; })) return false;
            fixture.launch();
            if (fixture.attempts() != 2) return false;

            settings->setProperty("page", 5);
            fixture.storeAvailable = false;
            if (!until("Settings finishes closing before it opens to SubDL", [&] { return !settings->isVisible(); })) return false;
            QMetaObject::invokeMethod(settings, "open");
            if (!until("online settings starts without credentials", [&] {
                return item("onlineKey") && item("onlineKey")->isVisible() && !service->configured();
            })) return false;
            click(item("saveBesideMedia"), .5);
            if (!until("online copy preference persists", [&] {
                return QSettings().value("subdl/saveBesideMedia").toBool();
            })) return false;
            if (!until("missing secret-tool shows the package to install before entering a key", [&] {
                auto *warning = item("onlineStorageWarning");
                return warning && warning->isVisible() &&
                    warning->property("text").toString().contains("sudo apt install libsecret-tools");
            })) return false;
            auto *keyField = item("onlineKey");
            keyField->setProperty("text", "bad key");
            click(item("onlineSaveKey"), .5);
            if (!until("malformed keys stay editable without a request", [&] {
                return fixture.requests.isEmpty() && item("onlineKeyError")->isVisible() &&
                    keyField->property("text") == "bad key" && !service->configured();
            })) return false;
            keyField->setProperty("text", " key-fixture ");
            click(item("onlineSaveKey"), .5);
            if (!until("a key lasts for the session without a credential store and never refills the editor", [&] {
                return !fixture.requests.isEmpty() && fixture.requests.last().rawHeader("Authorization") == "Bearer key-fixture" &&
                    fixture.requests.last().url() == QUrl("https://api.subdl.com/api/v2/me") &&
                    fixture.requests.last().rawHeader("User-Agent") == "Player v1.2.3" &&
                    service->temporary() && !fixture.stored() && keyField->property("text").toString().isEmpty();
            })) return false;
            if (!until("settings finish fading in", faded)) return false;
            shot("store");
            QMetaObject::invokeMethod(settings, "close");
            if (!until("settings close before the package is installed", [&] { return !item("onlineStorageWarning"); })) return false;
            fixture.storeAvailable = true;
            QMetaObject::invokeMethod(settings, "open");
            if (!until("reopening settings saves the session key and shows today's downloads", [&] {
                auto *left = item("onlineAllowance");
                return item("onlineStorageWarning") && !item("onlineStorageWarning")->isVisible() && !service->temporary() && fixture.stored() &&
                    left && left->isVisible() && left->property("text") == "47 of 50 downloads left today";
            })) return false;
            if (!until("settings finish fading in", faded)) return false;
            shot("saved");
            for (const auto &name : QSettings().allKeys())
                if (QSettings().value(name).toString().contains("key-fixture")) { qCritical() << "FAIL the key is in settings" << name; return false; }

            click(item("onlineChangeKey"), .5);
            keyField = item("onlineKey");
            if (!until("key editor opens ready for a replacement", [&] {
                return keyField->hasActiveFocus() && item("onlineCancelKey")->isVisible();
            })) return false;
            keyField->setProperty("text", "candidate-fixture");
            fixture.holdReplies = true;
            const auto beforeCheck = fixture.requests.size();
            keyPress(Qt::Key_Return);
            service->saveKey("duplicate");
            if (!until("Return checks the candidate once", [&] {
                return service->checkingKey() && fixture.requests.size() == beforeCheck + 1 &&
                    fixture.requests.last().rawHeader("Authorization") == "Bearer candidate-fixture" &&
                    keyField->property("readOnly").toBool() && !item("onlineSaveKey")->isEnabled() &&
                    item("onlineCancelKey")->isVisible() && item("onlineCancelKey")->isEnabled();
            })) return false;
            click(item("onlineCancelKey"), .5);
            if (!until("cancelling a key change keeps the saved key", [&] {
                return service->configured() && fixture.stored() && !keyField->isVisible() && keyField->property("text").toString().isEmpty();
            })) return false;
            fixture.holdReplies = false;
            click(item("onlineChangeKey"), .5);
            if (!until("key editor reopens ready for another try", [&] {
                return keyField->hasActiveFocus() && item("onlineCancelKey")->isVisible();
            })) return false;
            keyField->setProperty("text", "candidate-fixture");
            for (int code : {401, 0, 429, 503}) {
                fixture.status = code;
                click(item("onlineSaveKey"), .5);
                const char *expected = code == 401 ? "rejected this API key" : code == 0 ? "internet connection" : code == 429 ? "Too many requests" : "HTTP 503";
                if (!until("a key that couldn't be checked stays masked and never replaces the saved one", [&] {
                    return service->configured() && fixture.stored() && item("onlineKeyError")->isVisible() && service->message().contains(expected) &&
                        !service->message().contains("fixture") && item("onlineSaveKey")->isEnabled() && keyField->property("text") == "candidate-fixture";
                })) return false;
                if (code == 401) shot("key-error");
            }
            fixture.status = 200;
            fixture.lock(true);
            click(item("onlineSaveKey"), .5);
            if (!until("a locked store keeps the saved key and says so", [&] {
                return !service->busy() && fixture.stored() && service->message().contains("Unlock it") && !service->temporary();
            })) return false;
            fixture.lock(false);
            fixture.holdReplies = true;
            service->saveKey("candidate-fixture");
            QMetaObject::invokeMethod(settings, "close");
            if (!until("closing Settings cancels a pending key check", [&] {
                return !item("onlineKey") && !service->busy() && fixture.stored();
            })) return false;
            fixture.holdReplies = false;

            window.resize(previousSize);
            QMetaObject::invokeMethod(panel, "open");
            auto *content = panel->property("contentItem").value<QQuickItem *>();
            if (!content) return false;
            auto onlineItem = [content](const char *name) { return content->findChild<QQuickItem *>(name); };
            if (!until("online download panel shares storage choice and shows today's downloads", [&] {
                return onlineItem("onlineSaveBeside") && onlineItem("onlineSaveBeside")->isVisible() &&
                    onlineItem("onlineSaveBeside")->property("checked").toBool() &&
                    onlineItem("onlineAllowanceLeft")->property("text") == "47 of 50 downloads left today";
            })) return false;
            click(onlineItem("onlineSaveBeside"), .5);
            if (!until("online cache-only storage option", [&] {
                return !QSettings().value("subdl/saveBesideMedia", true).toBool();
            })) return false;
            if (!until("online search opens with the file's name", [&] {
                return panel->property("opened").toBool() && onlineItem("onlineQuery")->hasActiveFocus() &&
                    onlineItem("onlineQuery")->property("text") == service->suggestion();
            })) return false;
            auto *alert = onlineItem("onlineAlert");
            fixture.emptySearch = true;
            click(onlineItem("onlineSearchButton"), .5);
            if (!until("empty online search never starts or suggests local generation", [&] {
                auto *task = qmlContext(&root)->contextProperty("creation").value<QObject *>();
                return !service->busy() && onlineItem("onlineEmpty")->isVisible() && service->status().contains("for this file") &&
                    !pageShown("createPanel") && task && !task->property("busy").toBool();
            })) return false;
            fixture.emptySearch = false;
            click(onlineItem("onlineSearchButton"), .5);
            if (!until("the unedited name searches by file, best release first, with only this episode of a pack", [&] {
                if (service->busy() || service->results().size() != 3 || alert->isVisible() || service->hasMore()) return false;
                const auto url = fixture.work().last().url();
                const auto best = service->results()[0].toMap(), pack = service->results()[1].toMap(), weak = service->results()[2].toMap();
                return url.path() == "/api/v2/files/search" && url.query().contains("engine=local") &&
                    url.query(QUrl::FullyDecoded).contains("filename=" + QFileInfo(player.mediaPath()).fileName()) &&
                    best["id"] == "exact-file" && best["match"].toBool() && pack["id"] == "season-two" && pack["match"].toBool() &&
                    weak["id"] == "weak-file" && !weak["match"].toBool() && service->status().contains("Sample Show");
            })) return false;
            onlineItem("onlineResults")->setProperty("currentIndex", 1);
            frame();
            shot("downloads");

            const struct { int code; const char *error; QMap<QByteArray, QByteArray> headers; const char *text; } failures[] = {
                {401, R"({"error":{"code":"unauthorized"}})", {}, "rejected your API key"},
                {402, R"({"error":{"code":"pro_required"}})", {}, "paid SubDL plan"},
                {302, "", {{"Location", "https://untrusted.invalid/"}}, "unexpected address"},
                {404, R"({"error":"subtitle_not_found"})", {}, "no longer has"},
                {0, "", {}, "internet connection"},
                {429, R"({"error":{"code":"quota_exceeded"}})", {{"X-RateLimit-Reset", "7200"}}, "all of today’s SubDL downloads. You get more"}};
            for (const auto &failure : failures) {
                fixture.status = failure.code;
                fixture.error = failure.error;
                fixture.headers = failure.headers;
                const auto before = fixture.work().size();
                click(onlineItem("onlineDownload"), .5);
                if (!until("a failed download explains itself and keeps the selection and the key", [&] {
                    return !service->busy() && service->configured() && alert->isVisible() && fixture.work().size() == before + 1 &&
                        alert->property("title") == "Download failed" && alert->property("text").toString().contains(failure.text) &&
                        onlineItem("onlineDownload")->isEnabled();
                })) return false;
            }
            if (!service->allowance().startsWith("No downloads left.")) return false;
            shot("allowance");
            fixture.status = 200;
            fixture.headers = {};

            const auto file = fixture.file;
            fixture.file = "<html>Sign in</html>";
            click(onlineItem("onlineDownload"), .5);
            if (!until("a download that isn't a subtitle is refused and not kept", [&] {
                return !service->busy() && alert->isVisible() && alert->property("text").toString().contains("no subtitles Player can read") &&
                    QDir(fixture.directory.path()).isEmpty();
            })) return false;
            fixture.file = file;
            // Results still gliding after a scroll keep the animation clock running, and it misses a slow frame.
            auto clock = std::make_unique<SlideClock>();
            auto gliding = delayAnimations(*clock);
            if (!gliding) return false;
            QElapsedTimer noticed;
            qint64 readable = -1;
            QString notice;
            const auto watchNotice = QObject::connect(feedback, &QQuickItem::visibleChanged, &window, [&] {
                if (feedback->isVisible()) {
                    notice = feedbackMessage->property("text").toString();
                    noticed.start();
                } else if (noticed.isValid()) readable = noticed.elapsed();
            });
            const auto watchAttached = QObject::connect(service, &OnlineSubtitles::attached, &window, [&] { gliding.reset(); });
            click(onlineItem("onlineDownload"), .5);
            if (!until("the pack's episode downloads, attaches and is cached", [&] {
                const auto last = fixture.work().last();
                return !panel->property("visible").toBool() && QFileInfo::exists(fixture.directory.filePath("subdl-season-two.srt")) &&
                    last.url() == QUrl("https://dl.subdl.com/subtitle/season/two") &&
                    last.rawHeader("Authorization") == "Bearer key-fixture" && player.subtitles;
            }, clock.get())) return false;
            // Moving the pointer restarts a QML timer, which brings the others up to date.
            if (!until("the notice after a download hides on its own", [&] {
                pointer(video, .5, QEvent::MouseMove);
                return readable >= 0;
            }, clock.get())) return false;
            clock.reset();
            QObject::disconnect(watchNotice);
            QObject::disconnect(watchAttached);
            if (notice != "Subtitles downloaded" || readable < 2900) {
                qCritical() << "FAIL the notice after a download is short and stays for three seconds" << notice << readable << "ms";
                return false;
            }
            qInfo("PASS the notice after a download is short and stays for three seconds");
            QMetaObject::invokeMethod(panel, "open");
            if (!until("the panel reopens", [&] { return panel->property("opened").toBool() && onlineItem("onlineSearchButton")->isEnabled(); })) return false;
            click(onlineItem("onlineSearchButton"), .5);
            if (!until("the search repeats", [&] { return !service->busy() && service->results().size() == 3; })) return false;
            fixture.otherEpisodes = true;
            const auto beforePages = fixture.work().size();
            click(onlineItem("onlineSearchButton"), .5);
            if (!until("a page with only other episodes leads to the next one", [&] {
                return !service->busy() && service->results().size() == 3 && !service->hasMore() && fixture.work().size() == beforePages + 2;
            })) return false;
            fixture.otherEpisodes = false;
            const auto beforeCached = fixture.work().size();
            service->download(1);
            if (!until("a cached copy uses no download", [&] {
                return !panel->property("visible").toBool() && fixture.work().size() == beforeCached;
            })) return false;

            // Subtitles from OpenSubtitles, cached by an earlier version, still load.
            const auto earlier = fixture.directory.filePath("opensubtitles-42.srt");
            QFile old(earlier);
            if (!old.open(QIODevice::WriteOnly) || old.write(file) != file.size()) return false;
            old.close();
            if (!addsSubtitles(player, earlier)) return false;
            if (!until("a subtitle cached from OpenSubtitles still loads", [&] {
                for (const auto &track : player.subtitleTracks)
                    if (track.toMap()["selected"].toBool() && track.toMap()["title"].toString().contains("opensubtitles-42")) return true;
                return false;
            })) { qCritical() << player.subtitleTracks; return false; }

            QMetaObject::invokeMethod(panel, "open");
            if (!until("the panel opens again", [&] { return panel->property("opened").toBool() && onlineItem("onlineSearchButton")->isEnabled(); })) return false;
            onlineItem("onlineQuery")->setProperty("text", "Edited title");
            click(onlineItem("onlineSearchButton"), .5);
            if (!until("edited text searches by title", [&] {
                const auto url = fixture.work().last().url();
                return !service->busy() && service->results().size() == Subdl::PageSize && service->hasMore() &&
                    url.path() == "/api/v2/subtitles/search" && url.query(QUrl::FullyDecoded).contains("film_name=Edited title") && !url.query().contains("&page=");
            })) return false;
            service->searchMore();
            if (!until("more results never repeat a subtitle", [&] {
                return !service->busy() && !service->hasMore() && service->results().size() == Subdl::PageSize + 1 &&
                    !alert->isVisible() && fixture.work().last().url().query().contains("&page=2");
            })) return false;
            {
                // In the smallest window the heading wraps clear of its buttons, and the X stays in view
                // above the form, also once it has scrolled to the bottom.
                const auto sized = window.size();
                window.resize(300, 169);
                auto *heading = onlineItem("onlineHeading"), *settingsButton = onlineItem("onlineSettings");
                auto *closer = onlineItem("closeOnlineSubtitles"), *scroller = onlineItem("onlineScroll");
                auto *box = panel->property("background").value<QQuickItem *>();
                if (!heading || !settingsButton || !closer || !scroller || !box) return false;
                auto *flick = scroller->property("contentItem").value<QQuickItem *>();
                const auto inView = [&] {
                    const auto area = box->mapRectToScene(box->boundingRect()), button = closer->mapRectToScene(closer->boundingRect());
                    return closer->isVisible() && area.contains(button) && QRectF(QPointF(), window.size()).contains(button);
                };
                if (!until("the online heading wraps clear of Settings and the X in a small window", [&] {
                    const auto right = heading->mapToScene({qMin(heading->width(), heading->property("contentWidth").toReal()), 0}).x();
                    return flick && right <= settingsButton->mapToScene({0, 0}).x() && inView();
                })) return false;
                flick->setProperty("contentY", qMax(0., flick->property("contentHeight").toReal() - flick->height()));
                if (!until("the X stays in view when the form scrolls to the bottom", [&] {
                    return flick->property("contentY").toReal() > 0 && inView();
                })) return false;
                flick->setProperty("contentY", 0);
                window.resize(sized);
            }
            fixture.holdReplies = true;
            click(onlineItem("onlineSearchButton"), .5);
            if (!until("a search waits for its answer", [&] { return service->busy(); })) return false;
            click(onlineItem("closeOnlineSubtitles"), .5);
            if (!until("closing the panel cancels the search", [&] {
                // The panel takes every click until it has faded out.
                return !panel->property("visible").toBool() && !service->busy() && service->results().isEmpty();
            })) return false;
            fixture.holdReplies = false;

            for (const auto &request : std::as_const(fixture.requests))
                if (request.url().toString().contains("fixture") || request.url().scheme() != "https" || !request.url().host().endsWith(".subdl.com") ||
                    request.attribute(QNetworkRequest::RedirectPolicyAttribute).toInt() != QNetworkRequest::ManualRedirectPolicy) {
                    qCritical("FAIL a request left SubDL or carried the key in its address");
                    return false;
                }
            service->saveKey("replacement-fixture");
            if (!until("a checked replacement is written to the credential store", [&] {
                return service->configured() && !service->temporary() && fixture.stored("replacement-fixture");
            })) return false;
            service->removeKey();
            if (!until("removing the API key clears it everywhere", [&] {
                return !service->configured() && fixture.stored({}) && service->allowance().isEmpty() && !QSettings().value("subdl/credentialStored").toBool();
            })) return false;
        }
