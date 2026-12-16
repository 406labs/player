#pragma once
#include <QImage>
#include <QIODevice>

// Reads existing artwork or renders a waveform. The caller owns the cache.
QImage audioThumbnail(QIODevice &source, int side);

// The original Windows Media association also receives real video streams.
QImage explorerThumbnail(QIODevice &source, int side);
