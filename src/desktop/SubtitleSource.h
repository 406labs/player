#pragma once
#include "MediaExtraction.h"
#include "PlaybackStore.h"

namespace SubtitleSource {
// Read the underlying stream, even if the visible track is a temporary copy
// with timing corrections. Keep the original ASS for styled sync previews.
template<typename Done>
void extract(QObject *owner, MediaProcess *&process, QStringList args, const QVariantMap &track, Done done) {
    const auto codec = track.value("codec").toString().toLower();
    const bool styles = codec == "ass" || codec == "ssa";
    // Transcoding an SRT as UTF-8 can silently drop individual legacy-encoded cues.
    if (SubtitleTiming::isSrtSidecar(track)) args << "-c:s" << "copy";
    args << "-f" << (styles ? "ass" : "srt") << "pipe:1";
    MediaExtraction::extract(owner, process, args, [styles, done](const QByteArray &data) {
        if (styles) done(SubtitleTiming::styledSource(data, nullptr), data);
        else done(data, QByteArray{});
    });
}
}
