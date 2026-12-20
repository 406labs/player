#pragma once
#include <QStringList>

namespace FinderTags {
bool read(const QString &path, QStringList &tags);
bool write(const QString &path, const QStringList &tags);
bool mark(const QString &path, int color);
// Linux only. On macOS, Finder owns comments, so they go through AppleScript.
bool comment(const QString &path, int percent);
}
