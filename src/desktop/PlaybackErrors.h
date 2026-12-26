#pragma once

#include <QStringList>

// Explains in the error banner why mpv could not play a file.
QString playbackFailure(int mpvError, const QString &fileName);

// The name people know an audio format by, or the codec's own name.
QString audioFormat(const QString &codec);

// Explains why a video plays without sound when none of its audio tracks can be decoded.
QString undecodableAudio(const QStringList &codecs);
