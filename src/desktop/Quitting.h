#pragma once
// Ends Player even while a drive doesn't answer. Whoever starts a thread waits for it before any memory it uses goes.
// A thread that asks a drive that no longer answers can't be stopped, though, so that can take as long as the drive likes.
#include <chrono>
#include <cstdlib>
#include <thread>
#include <QtGlobal>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#else
#include <unistd.h>
#endif

namespace Quitting {
// Ends the program at once, without any cleaning up.
[[noreturn]] inline void end(int code) {
#ifdef Q_OS_WIN
    // _Exit stops the other threads here, but then still lets each library clean up. That never ends
    // if a stopped thread had a lock the clean-up needs, such as one that was starting a download.
    TerminateProcess(GetCurrentProcess(), UINT(code));
#endif
    std::_Exit(code);
}

// For all of the cleaning up together, which usually takes a fraction of this.
constexpr int patience = 1000;

// Call it once everything is saved, and then clean up as usual. A program that takes longer ends with this exit code
// while it still waits, so memory that is in use never goes. The next start removes the files it leaves behind.
inline void limit(int code) {
    std::thread([code] {
        std::this_thread::sleep_for(std::chrono::milliseconds(patience));
        end(code);
    }).detach();
}
}
