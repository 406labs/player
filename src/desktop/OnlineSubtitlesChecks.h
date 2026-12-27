#pragma once
#include "OnlineSubtitles.h"
#include <QJsonDocument>
#include <atomic>
#include <memory>
#include <QNetworkReply>
#include <QTemporaryDir>
#include <QTimer>

// Exercise Qt's actual request construction, reply handling and mpv attachment.
// All requests terminate here, the credential store is a variable and cached subtitles stay
// under a temporary root.
class OnlineSubtitlesFixture final : public QNetworkAccessManager {
    class Reply final : public QNetworkReply {
        QByteArray bytes;
    public:
        Reply(QObject *parent, int code, QByteArray data, const QMap<QByteArray, QByteArray> &headers = {}, bool pending = false)
            : QNetworkReply(parent), bytes(std::move(data)) {
            for (auto it = headers.cbegin(); it != headers.cend(); ++it) setRawHeader(it.key(), it.value());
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
    OnlineSubtitles &service;
    const std::shared_ptr<QByteArray> store = std::make_shared<QByteArray>();
    // The store is used off the main thread.
    const std::shared_ptr<std::atomic_bool> locked = std::make_shared<std::atomic_bool>(false);
    const std::shared_ptr<std::atomic_int> erasures = std::make_shared<std::atomic_int>(0);
public:
    QTemporaryDir directory;
    QList<QNetworkRequest> requests;
    int status = 200;
    bool holdReplies = false, emptySearch = false, otherEpisodes = false;
    QByteArray error = R"({"error":{"code":"unauthorized","message":"Not Authorized key-fixture"}})";
    QMap<QByteArray, QByteArray> headers;
    QByteArray file = "1\n00:00:00,000 --> 00:00:10,000\nFixture subtitle\n\n";
    int remaining = 47;
    bool storeAvailable = true;
    bool stored(const QByteArray &key = "key-fixture") const { return !service.busy() && *store == key; }
    void lock(bool value) { *locked = value; }
    // How often Player tried to delete the OpenSubtitles key.
    int attempts() const { return *erasures; }
    void launch() { service.forgetOpenSubtitles(); }
    // The searches and downloads among the requests. Asking for the account happens on its own.
    QList<QNetworkRequest> work() const {
        QList<QNetworkRequest> list;
        for (const auto &request : requests) if (request.url().path() != "/api/v2/me") list << request;
        return list;
    }
    explicit OnlineSubtitlesFixture(OnlineSubtitles &service) : service(service) {
        if (!service.headless || service.client) qFatal("Fixture requires an offline subtitle service");
        service.client = std::make_unique<SubdlClient>(this, "1.2.3");
        service.secretToolAvailable = [this] { return storeAvailable; };
        service.writeCredential = [store = store, locked = locked](const QByteArray &data) { if (!*locked) *store = data; return !*locked; };
        service.readCredential = [store = store, locked = locked](QByteArray &data) { data = *store; return !*locked && !data.isEmpty(); };
        service.eraseOpenSubtitles = [erasures = erasures, locked = locked] { ++*erasures; return !*locked; };
        service.cacheDirectory = directory.path();
    }
    ~OnlineSubtitlesFixture() override {
        service.cancelKeyCheck();
        service.cancel();
        SubdlClient::cancel(service.account);
        service.secretToolAvailable = {};
        service.writeCredential = {};
        service.readCredential = {};
        service.eraseOpenSubtitles = {};
        service.cacheDirectory.clear();
        service.client.reset();
    }
    QNetworkReply *createRequest(Operation op, const QNetworkRequest &request, QIODevice *body) override {
        requests.append(request);
        const auto url = request.url();
        const auto path = url.path();
        if (op != GetOperation || body) return new Reply(this, 405, {});
        if (path == "/api/v2/me")
            return new Reply(this, status, status == 200 ? R"({"plan":{"name":"Free"},"usage":{"downloads":{"limit":50,"remaining":)" + QByteArray::number(remaining) + "}}}" : error, headers, holdReplies);
        if (status != 200) return new Reply(this, status, error, headers, holdReplies);
        if ((path == "/api/v2/files/search" || path == "/api/v2/subtitles/search") && emptySearch)
            return new Reply(this, 200, R"({"status":true,"match":null,"subtitles":[]})", headers, holdReplies);
        // Without unpack=1 SubDL doesn't list an archive's files.
        if (path == "/api/v2/files/search" && !url.query().contains("unpack=1"))
            return new Reply(this, 200, R"({"status":true,"totalPages":1,"currentPage":1,"match":null,"subtitles":[{"n_id":"season","full_season":true,"season":1}]})", headers, holdReplies);
        if (path == "/api/v2/files/search" && otherEpisodes && !url.query().contains("&page=2"))
            return new Reply(this, 200, R"({"status":true,"totalPages":2,"currentPage":1,"match":{"title":"Sample Show","season":1,"episode":2,"confidence":"high"},"subtitles":[
                {"n_id":"other","release_name":"Sample.Show.S01E03","season":1,"episode":3,"match_score":0.5,"unpack_files":[{"file_n_id":"file","name":"other.srt","url":"/subtitle/other/file?api_key=key-fixture"}]}]})", headers, holdReplies);
        if (path == "/api/v2/files/search")
            return new Reply(this, 200, R"({"status":true,"totalPages":1,"currentPage":1,"match":{"title":"Sample Show","season":1,"episode":2,"confidence":"high"},"subtitles":[
                {"n_id":"weak","release_name":"Sample.Show.S01E02.HDTV-OTHER","name":"weak.srt","match_score":0.41,"hi":true,"unpack_files":[{"file_n_id":"file","name":"weak.srt","url":"/subtitle/weak/file?api_key=key-fixture"}]},
                {"n_id":"exact","release_name":"Sample.Show.S01E02.1080p.WEB-GROUP","name":"exact.srt","match_score":0.94,"unpack_files":[{"file_n_id":"file","name":"exact.srt","url":"/subtitle/exact/file?api_key=key-fixture"}]},
                {"n_id":"season","release_name":"Sample.Show.S01.1080p.WEB-GROUP","match_score":0.83,"full_season":true,"season":1,"unpack_files":[
                    {"file_n_id":"one","name":"Sample.Show.S01E01.srt","season":1,"episode":1,"url":"/subtitle/season/one?api_key=key-fixture"},
                    {"file_n_id":"two","name":"Sample.Show.S01E02.srt","season":1,"episode":2,"url":"/subtitle/season/two?api_key=key-fixture"}]}]})", headers, holdReplies);
        if (path == "/api/v2/subtitles/search") {
            // A full first page, then one that repeats a row and adds one.
            const bool second = url.query().contains("&page=2");
            QByteArray rows;
            for (int i = second ? 29 : 0; i < (second ? 31 : Subdl::PageSize); ++i)
                rows += (rows.isEmpty() ? "" : ",") + QByteArray(R"({"n_id":"title)") + QByteArray::number(i) + R"(","release_name":"Release )" + QByteArray::number(i) + R"(","unpack_files":[{"file_n_id":"file","name":"a.srt","url":"/subtitle/title/file?api_key=key-fixture"}]})";
            return new Reply(this, 200, R"({"status":true,"results":[{"name":"Episode"}],"totalPages":2,"currentPage":)" + QByteArray(second ? "2" : "1") + R"(,"subtitles":[)" + rows + "]}", headers, holdReplies);
        }
        // SubDL refuses this address for most subtitles and still counts a download.
        if (path.endsWith("/download")) return new Reply(this, 409, R"({"status":false,"error":"not_a_single_file"})");
        if (path == "/subtitle/season/two")
            return new Reply(this, 200, file, headers, holdReplies);
        return new Reply(this, 404, {});
    }
};
