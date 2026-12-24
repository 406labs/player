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
            fixture.storeAvailable = false;
            if (!until("Settings finishes closing before it opens to OpenSubtitles", [&] { return !settings->isVisible(); })) return false;
            QMetaObject::invokeMethod(settings, "open");
            if (!until("online settings starts without credentials", [&] {
                return item("openSubtitlesKey") && item("openSubtitlesKey")->isVisible() && !service->configured();
            })) return false;
            if (!until("credentials help aligns with the heading", [&] {
                auto *heading = item("credentialsHeading");
                auto *help = item("credentialsHelp");
                // QML anchors center the item, while Text's boundingRect depends on the font.
                return heading && help && heading->isVisible() && help->isVisible() &&
                    qAbs(heading->mapToItem(help, {0, heading->height()/2}).y() - help->height()/2) <= .5;
            })) return false;
            if (!until("credentials divider follows the field margins and separates key and login", [&] {
                auto *divider = item("credentialsDivider");
                auto *key = item("openSubtitlesKey");
                auto *username = item("onlineUsername");
                return divider && key && username &&
                    divider->isVisible() && divider->width() == username->width() &&
                    username->mapToItem(divider, {0, 0}).x() == 0 &&
                    key->mapToItem(divider, {0, key->height()}).y() < 0 &&
                    username->mapToItem(divider, {0, 0}).y() > divider->height();
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".credentials.png");
            click(item("saveBesideMedia"), .5);
            if (!until("online copy preference persists", [&] {
                return QSettings().value("openSubtitles/saveBesideMedia").toBool();
            })) return false;
            if (!until("missing secret-tool shows the package to install before entering a key", [&] {
                auto *warning = item("onlineStorageWarning");
                return warning && warning->isVisible() &&
                    warning->property("text").toString().contains("sudo apt install libsecret-tools");
            })) return false;
            auto *keyField = item("openSubtitlesKey");
            keyField->setProperty("text", "bad key");
            click(item("onlineSaveKey"), .5);
            if (!until("malformed keys stay editable without a request", [&] {
                return fixture.requests.isEmpty() && item("onlineKeyError")->isVisible() &&
                    keyField->property("text") == "bad key" && !service->configured();
            })) return false;
            keyField->setProperty("text", " key-fixture ");
            click(item("onlineSaveKey"), .5);
            if (!until("online API key never refills the editor", [&] {
                return fixture.requests.size() == 1 && fixture.requests.last().rawHeader("Api-Key") == "key-fixture" &&
                    service->temporary() && !fixture.storedKey() && item("onlineRemember")->isVisible() &&
                    !item("onlineRemember")->isEnabled() &&
                    item("openSubtitlesKey")->property("text").toString().isEmpty();
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".store.png");
            item("onlineUsername")->setProperty("text", "Viewer");
            item("onlinePassword")->setProperty("text", "password-fixture");
            click(item("onlineLogin"), .5);
            if (!until("online sign-in via secure fields", [&] {
                return service->signedIn() && service->temporary() && !item("onlineManagePassword")->isEnabled() &&
                    !service->passwordSaved() && !fixture.storedPassword() && fixture.requests.size() == 2 &&
                    fixture.requests.last().attribute(QNetworkRequest::RedirectPolicyAttribute).toInt() ==
                        QNetworkRequest::ManualRedirectPolicy &&
                    item("onlinePassword")->property("text").toString().isEmpty();
            })) return false;
            QMetaObject::invokeMethod(settings, "close");
            if (!until("settings close before the package is installed", [&] { return !item("onlineStorageWarning"); })) return false;
            fixture.storeAvailable = true;
            QMetaObject::invokeMethod(settings, "open");
            if (!until("reopening settings saves the session key and keeps password storage opt-in", [&] {
                return item("onlineStorageWarning") && !item("onlineStorageWarning")->isVisible() &&
                    service->signedIn() && !service->temporary() && fixture.storedKey() && !fixture.storedPassword() &&
                    item("onlineManagePassword")->isEnabled();
            })) return false;
            fixture.status = 401;
            service->search("Episode", 0, false, {});
            if (!until("online rejection keeps API key and account name", [&] {
                return service->configured() && service->needsSignIn() && service->username() == "Viewer";
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".rejected.png");
            fixture.status = 200;
            click(item("onlineRemember"), .5);
            item("onlinePassword")->setProperty("text", "password-fixture");
            click(item("onlineLogin"), .5);
            if (!until("explicit opt-in saves the password only in the credential store", [&] {
                return service->signedIn() && service->passwordSaved() && fixture.storedPassword() &&
                       !QSettings().contains("openSubtitles/password");
            })) return false;
            click(item("onlineManagePassword"), .5);
            if (!until("forgetting the password preserves the current session", [&] {
                return service->signedIn() && !service->passwordSaved() && !fixture.storedPassword();
            })) return false;
            click(item("onlineManagePassword"), .5);
            if (!until("already signed in users can enable automatic login", [&] {
                return item("onlinePassword")->isVisible() && item("onlinePassword")->property("text").toString().isEmpty();
            })) return false;
            item("onlinePassword")->setProperty("text", "password-fixture");
            click(item("onlineLogin"), .5);
            if (!until("account can opt in without signing out first", [&] {
                return service->passwordSaved() && fixture.storedPassword();
            })) return false;
            const auto sessionIntact = [&] {
                return service->signedIn() && service->username() == "Viewer" && service->passwordSaved() &&
                    fixture.storedKey() && fixture.storedPassword();
            };
            click(item("onlineChangeKey"), .5);
            keyField = item("openSubtitlesKey");
            keyField->setProperty("text", "candidate-fixture");
            fixture.holdKeyCheck = true;
            const auto beforeCheck = fixture.requests.size();
            keyField->forceActiveFocus();
            keyPress(Qt::Key_Return);
            service->saveKey("duplicate");
            if (!until("Return checks the candidate once without the saved session or media details", [&] {
                if (!service->checkingKey() || fixture.requests.size() != beforeCheck + 1) return false;
                const auto &req = fixture.requests.last();
                return req.url() == QUrl("https://api.opensubtitles.com/api/v1/features?query=player") &&
                    req.rawHeader("Api-Key") == "candidate-fixture" && !req.hasRawHeader("Authorization") &&
                    req.attribute(QNetworkRequest::RedirectPolicyAttribute).toInt() == QNetworkRequest::ManualRedirectPolicy &&
                    keyField->property("readOnly").toBool() && !item("onlineSaveKey")->isEnabled() &&
                    item("onlineCancelKey")->isVisible() && item("onlineCancelKey")->isEnabled();
            })) return false;
            click(item("onlineCancelKey"), .5);
            if (!until("cancelling a key change preserves the signed-in account", [&] {
                return sessionIntact() && !keyField->isVisible() && keyField->property("text").toString().isEmpty();
            })) return false;
            fixture.holdKeyCheck = false;
            click(item("onlineChangeKey"), .5);
            if (!until("key editor reopens ready for a replacement", [&] {
                return keyField->hasActiveFocus() && item("onlineCancelKey")->isVisible();
            })) return false;
            keyField->setProperty("text", "candidate-fixture");
            fixture.featureResponse = R"({"message":"candidate-fixture"})";
            fixture.redirects = {QUrl("https://untrusted.invalid/features")};
            for (int code : {401, 403, 0, 429, 503, 302, 200}) {
                fixture.status = code;
                const auto before = fixture.requests.size();
                click(item("onlineSaveKey"), .5);
                const bool rejected = code == 401 || code == 403;
                if (!until(rejected ? "rejected key preserves the saved account and masked input"
                                    : "unverified key can be retried without replacing credentials", [&] {
                    return fixture.requests.size() == before + 1 && sessionIntact() && item("onlineKeyError")->isVisible() &&
                        service->message().contains(rejected ? "rejected" : "verify") &&
                        !service->message().contains("candidate-fixture") && item("onlineSaveKey")->isEnabled() &&
                        !keyField->property("readOnly").toBool() && keyField->property("text") == "candidate-fixture";
                })) return false;
                if (code == 403 && !output.isEmpty()) capture().save(output + ".key-error.png");
            }
            fixture.featureResponse = R"({"data":[]})";
            keyField->setProperty("text", "key-fixture");
            const auto beforeRetry = fixture.requests.size();
            click(item("onlineSaveKey"), .5);
            if (!until("rechecking the saved key retains the session and remembered password", [&] {
                return fixture.requests.size() == beforeRetry + 1 && sessionIntact() && !keyField->isVisible() &&
                    !item("onlineKeyError")->isVisible();
            })) return false;
            fixture.holdKeyCheck = true;
            service->saveKey("candidate-fixture");
            QMetaObject::invokeMethod(settings, "close");
            if (!until("closing Settings cancels pending key verification", [&] {
                return !item("openSubtitlesKey") && sessionIntact();
            })) return false;
            fixture.holdKeyCheck = false;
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
            if (!until("online search opens with a valid session", [&] {
                return panel->property("opened").toBool() && onlineItem("onlineQuery")->hasActiveFocus();
            })) return false;
            onlineItem("onlineQuery")->setProperty("text", "Episode 10");
            auto *alert = onlineItem("onlineAlert");
            fixture.emptySearch = true;
            click(onlineItem("onlineSearchButton"), .5);
            if (!until("empty online search never starts or suggests local generation", [&] {
                auto *local = root.findChild<QObject *>("generatePanel");
                auto *task = qmlContext(&root)->contextProperty("transcription").value<QObject *>();
                return !service->busy() && onlineItem("onlineEmpty")->isVisible() && local &&
                    !local->property("visible").toBool() && task && !task->property("busy").toBool();
            })) return false;
            fixture.emptySearch = false;
            const auto beforeRedirect = fixture.requests.size();
            fixture.responses = {301, 200};
            // Change field order even when the fixture is too small for a movie hash.
            fixture.redirects = {QUrl("/api/v1/subtitles?query=episode+10&languages=en")};
            click(onlineItem("onlineSearchButton"), .5);
            if (!until("first page omits page=1 and accepts a same-endpoint query redirect", [&] {
                return !service->busy() && service->results().size() == 1 && alert && !alert->isVisible() &&
                    fixture.requests.size() == beforeRedirect + 2 &&
                    !fixture.requests.at(beforeRedirect).url().query().contains("page=") &&
                    fixture.requests.last().url().query() == "query=episode+10&languages=en" &&
                    fixture.requests.last().rawHeader("Authorization") == "Bearer session-fixture";
            })) return false;
            fixture.responses = {301};
            fixture.redirects = {QUrl("https://untrusted.invalid/api/v1/subtitles?query=other")};
            click(onlineItem("onlineSearchButton"), .5);
            if (!until("cross-host redirect stops before sending credentials and replaces the empty prompt", [&] {
                return !service->busy() && alert->isVisible() && !onlineItem("onlineEmpty")->isVisible() &&
                    fixture.requests.size() == beforeRedirect + 3 && service->signedIn() &&
                    alert->property("text").toString().contains("301") && alert->height() >= 50;
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".redirect.png");
            fixture.responses = {301, 301};
            fixture.redirects = {QUrl("?query=first"), QUrl("?query=second")};
            click(onlineItem("onlineSearchButton"), .5);
            if (!until("a second redirect stops and leaves search available", [&] {
                return !service->busy() && alert->isVisible() && fixture.requests.size() == beforeRedirect + 5 &&
                    onlineItem("onlineSearchButton")->isEnabled();
            })) return false;
            fixture.status = 401;
            const auto beforeRejected = fixture.requests.size();
            click(onlineItem("onlineSearchButton"), .5);
            auto *password = onlineItem("onlineRecoveryPassword");
            auto *submit = onlineItem("onlineRecoverySubmit");
            if (!until("rejected search focuses inline password and keeps the saved account", [&] {
                return service->needsSignIn() && service->username() == "Viewer" && password && submit &&
                    fixture.requests.size() == beforeRejected + 2 && !service->passwordSaved() && !fixture.storedPassword() &&
                    password->hasActiveFocus() && password->property("text").toString().isEmpty() &&
                    submit->isVisible() && !submit->isEnabled() && !onlineItem("onlineResults")->isVisible();
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".signin.png");
            password->setProperty("text", "wrong-fixture");
            keyPress(Qt::Key_Return);
            if (!until("invalid login clears password and displays inline error without retrying", [&] {
                return !service->busy() && service->needsSignIn() && onlineItem("onlineRecoveryError")->isVisible() &&
                    password->property("text").toString().isEmpty() && fixture.requests.last().url().path() == "/api/v1/login";
            })) return false;
            fixture.storeAvailable = false;
            service->initialize();
            if (!until("inline sign-in explains how to enable password storage", [&] {
                auto *warning = onlineItem("onlineRecoveryStoreProblem");
                return warning && warning->isVisible() && warning->property("text").toString().contains("sudo apt install libsecret-tools") &&
                    !onlineItem("onlineRecoveryRemember")->isEnabled();
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".signin-store.png");
            fixture.storeAvailable = true;
            service->initialize();
            if (!until("inline sign-in can remember the password once the package is installed", [&] {
                return !onlineItem("onlineRecoveryStoreProblem")->isVisible() && onlineItem("onlineRecoveryRemember")->isEnabled();
            })) return false;
            fixture.status = 200;
            click(onlineItem("onlineRecoveryRemember"), .5);
            password->setProperty("text", "password-fixture");
            click(submit, .5);
            if (!until("inline sign-in restores query and clears stale rejection", [&] {
                return service->signedIn() && service->passwordSaved() && service->status().isEmpty() && !password->isVisible() &&
                    password->property("text").toString().isEmpty() && onlineItem("onlineQuery")->hasActiveFocus() &&
                    onlineItem("onlineQuery")->property("text") == "Episode 10" && onlineItem("onlineSearchButton")->isEnabled();
            })) return false;
            fixture.token = "renewed-session";
            fixture.responses = {401, 200, 200};
            const auto beforeSearch = fixture.requests.size();
            click(onlineItem("onlineSearchButton"), .5);
            if (!until("expired session signs in once and retries the identical search", [&] {
                return service->results().size() == 1 && fixture.validLoginBody && fixture.storedPassword() &&
                    fixture.requests.size() == beforeSearch + 3 &&
                    fixture.requests.at(beforeSearch).url() == fixture.requests.last().url() &&
                    fixture.requests.at(beforeSearch).rawHeader("Authorization") == "Bearer session-fixture" &&
                    fixture.requests.at(beforeSearch+1).url().path() == "/api/v1/login" &&
                    fixture.requests.last().url().host() == "vip-api.opensubtitles.com" &&
                    fixture.requests.last().rawHeader("Api-Key") == "key-fixture" &&
                    fixture.requests.last().rawHeader("Authorization") == "Bearer renewed-session";
            })) return false;
            service->more();
            if (!until("online pagination preserves unique subtitles", [&] {
                return !service->busy() && !service->hasMore() && service->results().size() == 1 &&
                    !alert->isVisible() && fixture.requests.last().url().query().contains("page=2");
            })) return false;
            onlineItem("onlineResults")->setProperty("currentIndex", 0);
            frame();
            if (!output.isEmpty()) capture().save(output + ".downloads.png");
            fixture.status = 406;
            click(onlineItem("onlineDownload"), .5);
            if (!until("download allowance error preserves selection and account", [&] {
                return !service->busy() && service->signedIn() && alert->isVisible() &&
                    alert->property("text").toString().contains("allowance") &&
                    onlineItem("onlineDownload")->isEnabled() && fixture.requests.last().url().path() == "/api/v1/download";
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".allowance.png");
            fixture.status = 200;
            fixture.responses = {401, 200, 200};
            const auto beforeDownload = fixture.requests.size();
            click(onlineItem("onlineDownload"), .5);
            if (!until("download omits credentials, attaches and caches subtitle", [&] {
                return !panel->property("visible").toBool() && fixture.requests.size() == beforeDownload + 4 &&
                    fixture.requests.at(beforeDownload+1).url().path() == "/api/v1/login" && fixture.validLoginBody &&
                    QFileInfo::exists(fixture.directory.filePath("opensubtitles-42.srt")) &&
                    fixture.requests.last().url().host() == "files.opensubtitles.com" &&
                    !fixture.requests.last().hasRawHeader("Api-Key") &&
                    !fixture.requests.last().hasRawHeader("Authorization") && player.subtitles;
            })) return false;
            const auto beforeReplay = fixture.requests.size();
            fixture.responses = {401, 200, 401};
            service->search("Episode", 0, false, {});
            if (!until("another rejection after renewal stops without looping", [&] {
                return !service->busy() && service->needsSignIn() && !service->passwordSaved() &&
                    fixture.requests.size() == beforeReplay + 3;
            })) return false;
            service->signIn("Viewer", "password-fixture", true);
            if (!until("manual login can re-enable password storage", [&] {
                return service->signedIn() && service->passwordSaved();
            })) return false;
            service->signOut();
            if (!until("signing out deletes the saved password and keeps the API key", [&] {
                return service->configured() && !service->signedIn() && !service->passwordSaved() && !fixture.storedPassword();
            })) return false;
            service->saveKey("replacement-fixture");
            if (!until("verified replacement is written to the credential store", [&] {
                return service->configured() && !service->temporary() && fixture.storedKey("replacement-fixture");
            })) return false;
            service->removeKey();
            if (!until("removing the API key clears credentials", [&] { return !service->configured(); })) return false;
        }
