#pragma once

#include <QJsonObject>
#include <QUrl>
#include <QVariant>
#include <optional>

namespace SubtitleData {
constexpr int MaxBytes = 5'000'000;

struct Search {
    QString title, language, hash;
    int season = -1, episode = -1, imdb = 0;
    QStringList names;
    QByteArray query(int page) const;
    QVariantList results(const QJsonObject &response, const QVariantList &existing) const;
};

Search searchFor(const QString &title, const QString &language, const QVariantMap &hints);
QString fingerprint(const QString &path);
bool apiHost(const QString &host);
std::optional<QJsonObject> playerCredentials(const QJsonObject &document);
bool downloadUrl(const QUrl &url);
bool validSubtitle(const QByteArray &data);
QString cacheFile(const QString &folder, int id);
bool saveCache(const QString &path, const QByteArray &data);
QString saveBeside(const QString &media, const QString &language, int id, const QByteArray &data);
}
