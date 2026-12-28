#pragma once
#include <QtGlobal>

namespace ProcessPriority {
// Lets everything else go before a program that was just started, so playback stays smooth.
// Set it before the program starts its threads: on Linux, only new ones follow. False if it fails.
bool lower(qint64 process);
}
