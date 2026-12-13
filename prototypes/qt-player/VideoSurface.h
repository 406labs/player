#pragma once
#include <QQuickFramebufferObject>
#include "Playback.h"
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
    VideoSurface();
    Playback *player() const { return playback; }
    void setPlayer(Playback *value);
    Renderer *createRenderer() const override;
private:
    Playback *playback = nullptr;
};
