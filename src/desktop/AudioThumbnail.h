#pragma once
#include <QImage>
#include <QIODevice>

// Reads a seekable stream. The file manager owns the thumbnail and its cache.
QImage audioThumbnail(QIODevice &source, int side);
