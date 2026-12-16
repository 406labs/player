#pragma once
#include <QImage>
#include <QIODevice>

// Reads existing artwork or renders a waveform. The caller owns the cache.
QImage audioThumbnail(QIODevice &source, int side);
