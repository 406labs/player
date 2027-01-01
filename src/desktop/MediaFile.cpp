#include "MediaFile.h"
#include "History.h"
#include <QDateTime>
#include <QFileInfo>

MediaFile MediaFile::read(const QString &path, const std::function<Volume(const QString &folder)> &volumeAt) {
    const QFileInfo opened(path), info(opened.canonicalFilePath());
    const auto listed = listedPath(path);
    if (listed.isEmpty() || !info.isFile() || !info.isReadable() || !History::supportsMedia(opened)) return {};
    MediaFile file;
    file.path = info.filePath();
    file.listed = listed;
    file.size = info.size();
    file.modified = info.lastModified().toMSecsSinceEpoch();
    file.volume = volumeAt(QFileInfo(file.path).absolutePath());
    file.record = PlaybackStore().load(file.path);
    file.snapshot = LoudnessScan::snapshot(file.path);
    return file;
}
