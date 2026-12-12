#pragma once
#include <QQuickFramebufferObject>
#include "Playback.h"
class VideoSurface : public QQuickFramebufferObject {
    Q_OBJECT
    Q_PROPERTY(Playback *player READ player WRITE setPlayer)
public:
    VideoSurface();
    Playback *player() const { return playback; }
    void setPlayer(Playback *value);
    Renderer *createRenderer() const override;
private:
    Playback *playback = nullptr;
};
