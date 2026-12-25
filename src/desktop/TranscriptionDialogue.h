#pragma once
#include "TranscriptionCues.h"

namespace TranscriptionCues {
// Follows a known text against a passage of audio. Nothing is transcribed
// again: the model only says how likely each continuation is.
class Listener {
public:
    virtual ~Listener() = default;
    virtual bool open(int start, int end) = 0;
    virtual bool say(const QString &text) = 0;
    // Log likelihood that this text comes next. Empty means the speech ends.
    virtual double chance(const QString &text) = 0;
    // How much more likely than the same speaker going on a turn has to be.
    virtual double margin() const { return 1; }
};

// Restores sentence marks in lines Whisper left bare and records where a line
// passes to another speaker. Words, their order and their times don't change.
void annotate(Segments &lines, const QByteArray &language, Listener &listener,
              const std::function<void(int percent)> &progress = {});
}
