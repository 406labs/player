#pragma once
#include <QtGlobal>

namespace SystemMemory {
// Bytes other programs could use now without swapping, or -1 if unknown.
qint64 available();
}
