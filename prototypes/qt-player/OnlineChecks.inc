        {
            auto *service = qobject_cast<OpenSubtitles *>(qmlContext(&root)->contextProperty("onlineSubs").value<QObject *>());
            auto *panel = root.findChild<QObject *>("onlinePanel");
            auto *settings = item("settingsWindow");
            if (!service || !panel || !settings) return false;
            OpenSubtitlesFixture fixture(*service);
            if (!fixture.directory.isValid()) return false;
            const auto previousSize = window.size();
            window.resize(880, 780);
            settings->setProperty("page", 5);
            QMetaObject::invokeMethod(settings, "open");
            if (!until("online settings starts without credentials", [&] {
                return item("openSubtitlesKey") && item("openSubtitlesKey")->isVisible() && !service->configured();
            })) return false;
            click(item("saveBesideMedia"), .5);
            if (!until("online copy preference persists", [&] {
                return QSettings().value("openSubtitles/saveBesideMedia").toBool();
            })) return false;
            item("openSubtitlesKey")->setProperty("text", "key-fixture");
            click(item("onlineSaveKey"), .5);
            if (!until("online API key never refills the editor", [&] {
                return service->configured() && item("openSubtitlesKey")->property("text").toString().isEmpty();
            })) return false;
            item("onlineUsername")->setProperty("text", "Viewer");
            item("onlinePassword")->setProperty("text", "password-fixture");
            click(item("onlineLogin"), .5);
            if (!until("online sign-in via secure fields", [&] {
                return service->signedIn() && fixture.requests.size() == 1 &&
                    fixture.requests.last().attribute(QNetworkRequest::RedirectPolicyAttribute).toInt() ==
                        QNetworkRequest::ManualRedirectPolicy &&
                    item("onlinePassword")->property("text").toString().isEmpty();
            })) return false;
            fixture.status = 401;
            service->search("Episode", 0, false, {});
            if (!until("online rejection keeps API key and account name", [&] {
                return service->configured() && service->needsSignIn() && service->username() == "Viewer";
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".rejected.png");
            fixture.status = 200;
            item("onlinePassword")->setProperty("text", "password-fixture");
            click(item("onlineLogin"), .5);
            if (!until("online reauthentication", [&] { return service->signedIn(); })) return false;
            QMetaObject::invokeMethod(settings, "close");
            window.resize(previousSize);
            QMetaObject::invokeMethod(panel, "open");
            auto *content = panel->property("contentItem").value<QQuickItem *>();
            if (!content) return false;
            auto onlineItem = [content](const char *name) { return content->findChild<QQuickItem *>(name); };
            if (!until("online download panel shares storage choice", [&] {
                return onlineItem("onlineSaveBeside") && onlineItem("onlineSaveBeside")->isVisible() &&
                    onlineItem("onlineSaveBeside")->property("checked").toBool();
            })) return false;
            click(onlineItem("onlineSaveBeside"), .5);
            if (!until("online cache-only storage option", [&] {
                return !QSettings().value("openSubtitles/saveBesideMedia").toBool();
            })) return false;
            click(onlineItem("onlineSearchButton"), .5);
            if (!until("authenticated search uses allowed host", [&] {
                return service->results().size() == 1 &&
                    fixture.requests.last().url().host() == "vip-api.opensubtitles.com" &&
                    fixture.requests.last().rawHeader("Api-Key") == "key-fixture" &&
                    fixture.requests.last().rawHeader("Authorization") == "Bearer session-fixture";
            })) return false;
            service->more();
            if (!until("online pagination preserves unique subtitles", [&] {
                return !service->busy() && !service->hasMore() && service->results().size() == 1;
            })) return false;
            onlineItem("onlineResults")->setProperty("currentIndex", 0);
            frame();
            if (!output.isEmpty()) capture().save(output + ".downloads.png");
            fixture.status = 406;
            click(onlineItem("onlineDownload"), .5);
            if (!until("download allowance error preserves selection and account", [&] {
                return !service->busy() && service->signedIn() && !service->status().isEmpty() &&
                    onlineItem("onlineDownload")->isEnabled() && fixture.requests.last().url().path() == "/api/v1/download";
            })) return false;
            fixture.status = 200;
            click(onlineItem("onlineDownload"), .5);
            if (!until("download omits credentials, attaches and caches subtitle", [&] {
                return !panel->property("visible").toBool() &&
                    QFileInfo::exists(fixture.directory.filePath("opensubtitles-42.srt")) &&
                    fixture.requests.last().url().host() == "files.opensubtitles.com" &&
                    !fixture.requests.last().hasRawHeader("Api-Key") &&
                    !fixture.requests.last().hasRawHeader("Authorization") && player.subtitles;
            })) return false;
        }
