#pragma once
#include <QStringList>

namespace FinderTags {
bool read(const QString &path, QStringList &tags);
bool write(const QString &path, const QStringList &tags);
// False unless every file in the folder was updated. tagged says whether the file itself got the tag.
bool mark(const QString &path, int color, bool *tagged = nullptr);
// Linux only. On macOS, Finder owns comments, so they go through AppleScript.
bool comment(const QString &path, int percent);
}
