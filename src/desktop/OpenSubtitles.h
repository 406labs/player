#pragma once
#include "SubtitleQueue.h"

class Playback;

// The jobs that make the open video's subtitles. When someone leaves the video while one is running, Player asks whether
// it should go on. It does that in the queue, and comes back when the video opens again.
class OpenSubtitles final : public QObject {
    Q_OBJECT
    // Whether the question is on screen. The video is paused meanwhile.
    Q_PROPERTY(bool asking READ asking NOTIFY askingChanged)
public:
    OpenSubtitles(Playback &player, SubtitleQueue &queue, TranscriptionModels &speech, TranscriptionModels &translators,
                  SubtitleTurn &turn, const SubtitleWork::Programs &programs);
    ~OpenSubtitles() override;
    // Another one after traded().
    SubtitleWork &work() const { return *set; }
    bool asking() const { return bool(leave); }
    // The answers: leave and keep creating them, leave and stop, or stay in the video.
    Q_INVOKABLE void keep();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void stay();
signals:
    void changed();
    void traded();
    void askingChanged();
private:
    Playback &player;
    SubtitleQueue &queue;
    std::unique_ptr<SubtitleWork> set;
    // What leaves the video, while there's no answer.
    std::function<void()> leave;
    // The video has its own tracks again, so a job can go on with them.
    bool restored = false, returning = false;
    VideoTracks tracks() const;
    bool ask(const std::function<void()> &go);
    void follow();
    // Runs something that can put another set in place of this one.
    void trade(const std::function<void()> &with);
    void show();
    void handOver();
    void comeBack();
};
