#pragma once
#include <QDir>
#include <QJsonArray>
#include <QSet>
#include <QUrl>
#include <algorithm>

// Convert only local URLs and ordinary history fields. Do not dereference bookmarks.
inline QVariantList swiftHistory(const QJsonArray &source, int limit) {
    QVariantList entries;
    auto rows = source.toVariantList();
    std::stable_sort(rows.begin(), rows.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap()["lastPlayed"].toDouble() > b.toMap()["lastPlayed"].toDouble();
    });
    QSet<QString> seen;
    for (const auto &row : rows) {
        auto data = row.toMap();
        const auto url = data["url"].toUrl();
        if (!url.isLocalFile() || !QDir::isAbsolutePath(url.toLocalFile())) continue;
        const auto path = QDir::cleanPath(url.toLocalFile());
        if (seen.contains(path)) continue;
        seen.insert(path);
        entries.append(QVariantMap{{"path", path}, {"position", qMax(0., data["position"].toDouble())},
            {"duration", qMax(0., data["duration"].toDouble())}, {"chapter", data["chapterTitle"].toString()},
            {"bookmarks", data["bookmarkCount"].toInt()}, {"date", data["lastPlayed"].toLongLong() + 978307200}});
        if (entries.size() == limit) break;
    }
    return entries;
}
