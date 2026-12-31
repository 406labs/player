#pragma once
#include <QtGlobal>

namespace ProcessPriority {
// Lets everything else go before a program that was just started, so playback stays smooth.
// Set it before the program starts its threads: on Linux, only new ones follow. False if it fails.
bool lower(qint64 process);
// Stops a program where it is, or lets it go on. One that is held can still be killed.
bool hold(qint64 process, bool on);
}
