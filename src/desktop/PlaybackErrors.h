#pragma once

#include <QString>

// Explains in the error banner why mpv could not play a file.
QString playbackFailure(int mpvError, const QString &fileName);
