#pragma once
#include "MediaProcess.h"
#include <QImage>
#include <functional>
#include <utility>

// The picture of the open file for the system's media controls. FFmpeg reads it once per file.
class MediaArtwork final : public QObject {
public:
    explicit MediaArtwork(std::function<void()> ready) : ready(std::move(ready)) {
        still.setStandardErrorFile(MediaProcess::nullDevice());
        connect(&still, &MediaProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
            const QImage image = status == QProcess::NormalExit && code == 0
                ? QImage::fromData(still.readAllStandardOutput(), "JPEG") : QImage();
            if (image.isNull()) return;
            picture = image;
            this->ready();
        });
    }
    ~MediaArtwork() override {
        still.disconnect(this);
        still.kill();
        still.waitForFinished(1000);
    }
    const QString &file() const { return path; }
    const QImage &image() const { return picture; }
    void request(const QString &file, const QStringList &arguments) {
        // A killed extraction finishes as a crash, so its partial output is never used.
        still.kill();
        still.waitForFinished(1000);
        path = file;
        picture = {};
        if (!file.isEmpty()) still.start("ffmpeg", arguments);
    }

private:
    std::function<void()> ready;
    MediaProcess still;
    QString path;
    QImage picture;
};
