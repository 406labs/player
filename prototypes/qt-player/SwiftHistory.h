#pragma once
#include <QDir>
#include <QJsonArray>
#include <QSet>
#include <QUrl>
#include <algorithm>

#ifdef Q_OS_MACOS
#include <CoreFoundation/CoreFoundation.h>

// Swift stores a Finder bookmark alongside the last known path. Follow moves
// without prompting, mounting offline volumes or acquiring a security scope.
inline QUrl resolveHistoryBookmark(const QUrl &fallback, const QByteArray &encoded) {
    if (encoded.isEmpty()) return fallback;
    const auto bytes = QByteArray::fromBase64(encoded, QByteArray::AbortOnBase64DecodingErrors);
    if (bytes.isEmpty()) return fallback;
    auto bookmark = bytes.toCFData();
    const auto options = kCFURLBookmarkResolutionWithoutUIMask | kCFURLBookmarkResolutionWithoutMountingMask
                       | kCFURLBookmarkResolutionWithoutImplicitStartAccessing;
    auto resolved = CFURLCreateByResolvingBookmarkData(nullptr, bookmark, options, nullptr, nullptr, nullptr, nullptr);
    CFRelease(bookmark);
    if (!resolved) return fallback;
    const auto url = QUrl::fromCFURL(resolved);
    CFRelease(resolved);
    if (!url.isLocalFile() || !url.host().isEmpty() || !QDir::isAbsolutePath(url.toLocalFile())) return fallback;
    // Preserve aliases such as /var and /private/var when nothing moved.
    return QFileInfo(url.toLocalFile()) == QFileInfo(fallback.toLocalFile()) ? fallback : url;
}
#endif

inline QVariantList swiftHistory(const QJsonArray &source, int limit, bool *valid = nullptr) {
    if (valid) *valid = true;
    QVariantList entries;
    auto rows = source.toVariantList();
    std::stable_sort(rows.begin(), rows.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap()["lastPlayed"].toDouble() > b.toMap()["lastPlayed"].toDouble();
    });
    QSet<QString> seen;
    for (const auto &row : rows) {
        auto data = row.toMap();
        auto url = data["url"].toUrl();
        if (!url.isLocalFile() || !QDir::isAbsolutePath(url.toLocalFile())) {
            if (valid) *valid = false;
            continue;
        }
#ifdef Q_OS_MACOS
        url = resolveHistoryBookmark(url, data.value("bookmark").toByteArray());
#endif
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
