#pragma once
#include "MediaExtraction.h"
#include <QImage>
#include <functional>
#include <utility>

// The picture of the open file for the system's media controls. FFmpeg reads it once per file.
class MediaArtwork final : public QObject {
public:
    explicit MediaArtwork(std::function<void()> ready) : ready(std::move(ready)) {}
    ~MediaArtwork() override { MediaExtraction::stop(process); }
    const QString &file() const { return path; }
    const QImage &image() const { return picture; }
    void request(const QString &file, const QStringList &arguments) {
        MediaExtraction::stop(process);
        path = file;
        picture = {};
        if (file.isEmpty()) return;
        MediaExtraction::run(this, process, "ffmpeg", arguments, [this](const QByteArray &data) {
            picture = QImage::fromData(data, "JPEG");
            if (!picture.isNull()) ready();
        });
    }

private:
    std::function<void()> ready;
    MediaProcess *process = nullptr;
    QString path;
    QImage picture;
};
