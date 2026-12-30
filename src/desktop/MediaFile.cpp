#include "MediaFile.h"
#include "History.h"
#include "Loudness.h"
#include <QDateTime>
#include <QFileInfo>

MediaFile MediaFile::read(const QString &path, const std::function<Volume(const QString &folder)> &volumeAt) {
    const QFileInfo info(path);
    if (!info.isFile() || !info.isReadable() || !History::supportsMedia(info)) return {};
    MediaFile file;
    file.path = info.canonicalFilePath();
    file.size = info.size();
    file.modified = info.lastModified().toMSecsSinceEpoch();
    file.volume = volumeAt(QFileInfo(file.path).absolutePath());
    file.record = PlaybackStore().load(file.path);
    file.levels = LoudnessScan::stored(file.path).value_or(QMap<int, double>{});
    return file;
}
