#pragma once
#include "SubtitleCreation.h"
#include "VideoTracks.h"

// The jobs that make one video's subtitles. The open video has a set of them and the queue has another. A job that goes
// on without its video, or gets it back, moves by trading the two sets, so nothing in it starts over.
struct SubtitleWork {
    struct Programs {
        QString whisper, translator, transcriptions, translations;
        LocalTranslation::Detector detector;
    };
    // Whom the subtitles are for: what's saved with the video, and where the new ones go.
    struct Owner {
        const PlaybackRecord *record;
        GeneratedSubtitle::Attach attach;
        // What each job waits for, unless the owner does that itself.
        SubtitleTurn *turn = nullptr;
    };
    SubtitleWork(TranscriptionModels &speech, TranscriptionModels &translators, const Programs &programs, const Owner &owner)
        : owner(owner), transcription(speech, *owner.record, owner.attach, programs.whisper, programs.transcriptions),
          translation(translators, *owner.record, owner.attach, programs.translator, programs.translations, programs.detector),
          creation(transcription, translation, speech, translators, {}, owner.turn) {}

    void show(const QString &video, const VideoTracks &tracks) {
        translation.setSource(video, tracks.subtitles);
        transcription.setSource(video, tracks.hasVideo, tracks.duration, tracks.audio, tracks.start);
        creation.setMedia(video, tracks.hasVideo, tracks.audio, tracks.subtitles);
    }
    // Also stops a job that hasn't finished.
    void clear() {
        creation.setMedia({}, false, {}, {});
        transcription.clear();
        translation.clear();
    }
    // Each owner gets the other's set.
    static void trade(std::unique_ptr<SubtitleWork> &one, std::unique_ptr<SubtitleWork> &other) {
        std::swap(one, other);
        const auto owner = one->owner;
        one->serve(other->owner);
        other->serve(owner);
    }

    Owner owner;
    LocalTranscription transcription;
    LocalTranslation translation;
    SubtitleCreation creation;

private:
    void serve(const Owner &next) {
        owner = next;
        creation.setTurn(owner.turn);
        transcription.serve(*owner.record, owner.attach);
        translation.serve(*owner.record, owner.attach);
    }
};
