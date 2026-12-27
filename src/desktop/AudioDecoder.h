#pragma once

#include <QString>

// False when FFmpeg can't start a decoder for this audio stream, so mpv couldn't either.
// True when that can't be told without mpv.
bool audioDecoderStarts(const QString &path, int stream, const QString &codec);
