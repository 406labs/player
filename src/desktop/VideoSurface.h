#pragma once
#include <QQuickFramebufferObject>
#include "Playback.h"
#include <memory>
class VideoSurface : public QQuickFramebufferObject {
    Q_OBJECT
    Q_PROPERTY(Playback *player READ player WRITE setPlayer)
public:
    // Written and sampled on the same thread in the offscreen benchmark.
    struct Counters {
        qint64 renders = 0, newFrames = 0;
        QSize size;
    };
    Counters *counters = nullptr;
    // The size of the framebuffer. Set while the GUI thread waits for the scene graph.
    QSize framebuffer;
    VideoSurface();
    Playback *player() const { return playback; }
    void setPlayer(Playback *value);
    // Without a file there's no picture to hold.
    bool hasMedia() const { return media; }
    Renderer *createRenderer() const override;
    struct Pictures;
private:
    void updateMedia();
    Playback *playback = nullptr;
    const std::shared_ptr<Pictures> pictures;
    bool media = false;
};
