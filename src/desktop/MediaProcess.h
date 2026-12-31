#pragma once
#include <QProcess>

// Starts FFmpeg and other tools while something may be playing.
#if defined(Q_OS_MACOS)
#include "macos/MediaProcess.h"
#elif defined(Q_OS_WIN)
#include "windows/MediaProcess.h"
#else
using MediaProcess = QProcess;
#endif
