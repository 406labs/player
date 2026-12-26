#pragma once
#include <QProcess>

// Starts FFmpeg and other tools while something may be playing.
#ifdef Q_OS_MACOS
#include "macos/MediaProcess.h"
#else
using MediaProcess = QProcess;
#endif
