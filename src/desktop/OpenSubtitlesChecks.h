#pragma once
#include "OpenSubtitles.h"
#include <QJsonDocument>
#include <memory>
#include <QNetworkReply>
#include <QTemporaryDir>
#include <QTimer>

// Exercise Qt's actual request construction, reply handling and mpv attachment.
// All requests terminate here and cached subtitles stay under a temporary root.
class OpenSubtitlesFixture final : public QNetworkAccessManager {
    class Reply final : public QNetworkReply {
        QByteArray bytes;
    public:
        Reply(QObject *parent, int code, QByteArray data, const QUrl &target = {}, bool pending = false)
            : QNetworkReply(parent), bytes(std::move(data)) {
            if (!target.isEmpty()) setAttribute(QNetworkRequest::RedirectionTargetAttribute, target);
            open(QIODevice::ReadOnly);
            if (pending) return;
            QTimer::singleShot(0, this, [this, code] {
                if (isFinished()) return;
                if (!code) setError(QNetworkReply::TimeoutError, "Timeout");
                setAttribute(QNetworkRequest::HttpStatusCodeAttribute, code);
                setFinished(true);
                emit finished();
            });
        }
        void abort() override {
            setFinished(true);
            emit finished();
        }
        qint64 bytesAvailable() const override { return bytes.size() + QNetworkReply::bytesAvailable(); }
        qint64 readData(char *target, qint64 max) override {
            if (bytes.isEmpty()) return -1;
            const auto count = qMin(qint64(bytes.size()), max);
            memcpy(target, bytes.constData(), count);
            bytes.remove(0, count);
            return count;
        }
    };
    OpenSubtitles &service;
    const std::shared_ptr<QByteArray> store = std::make_shared<QByteArray>();
public:
    QTemporaryDir directory;
    QList<QNetworkRequest> requests;
    int status = 200;
    QList<int> responses;
    QList<QUrl> redirects;
    bool validLoginBody = true;
    bool holdKeyCheck = false, emptySearch = false;
    QByteArray featureResponse = R"({"data":[]})";
    QByteArray token = "session-fixture";
    bool storeAvailable = true;
    bool storedKey(const QString &key = "key-fixture") const {
        return !service.busy() && QJsonDocument::fromJson(*store).object().value("key") == key;
    }
    bool storedPassword() const {
        return !service.busy() && QJsonDocument::fromJson(*store).object().value("password") == "password-fixture";
    }
    explicit OpenSubtitlesFixture(OpenSubtitles &service) : service(service) {
        if (!service.headless || service.network) qFatal("Fixture requires an offline subtitle service");
        service.network = this;
        service.secretToolAvailable = [this] { return storeAvailable; };
        service.writeCredential = [store = store](const QByteArray &data) { *store = data; return true; };
        service.readCredential = [store = store](QByteArray &data) { data = *store; return true; };
        service.cacheDirectory = directory.path();
    }
    ~OpenSubtitlesFixture() override {
        service.cancelKeyCheck();
        service.cancel();
        service.cancelLogin();
        service.secretToolAvailable = {};
        service.writeCredential = {};
        service.readCredential = {};
        service.cacheDirectory.clear();
        service.network = nullptr;
    }
    QNetworkReply *createRequest(Operation op, const QNetworkRequest &request, QIODevice *body) override {
        requests.append(request);
        const auto path = request.url().path();
        const int code = responses.isEmpty() ? status : responses.takeFirst();
        if (code >= 300 && code < 400 && !redirects.isEmpty())
            return new Reply(this, code, {}, redirects.takeFirst());
        if (path == "/api/v1/features" && op == GetOperation && !body)
            return new Reply(this, code, featureResponse, {}, holdKeyCheck);
        if (path == "/api/v1/login") {
            const auto login = QJsonDocument::fromJson(body ? body->readAll() : QByteArray()).object();
            if (code == 200) validLoginBody &= login.value("username") == "Viewer" &&
                login.value("password") == "password-fixture" && !request.hasRawHeader("Authorization") &&
                request.url().host() == "api.opensubtitles.com";
            return new Reply(this, code, R"({"token":")" + token + R"(","base_url":"vip-api.opensubtitles.com"})");
        }
        if (path == "/api/v1/subtitles" && emptySearch)
            return new Reply(this, code, R"({"total_pages":1,"data":[]})");
        if (path == "/api/v1/subtitles")
            return new Reply(this, code, R"({"total_pages":2,"data":[{"attributes":{"language":"en","release":"Sample release","download_count":10,"files":[{"file_id":42,"file_name":"Episode 10.srt"}]}}]})");
        if (path == "/api/v1/download")
            return new Reply(this, code, R"({"link":"https://files.opensubtitles.com/subtitle","remaining":4})");
        if (path == "/subtitle")
            return new Reply(this, status, "1\n00:00:00,000 --> 00:00:10,000\nFixture subtitle\n\n");
        return new Reply(this, 404, {});
    }
};
