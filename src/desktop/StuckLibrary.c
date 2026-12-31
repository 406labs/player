// A library whose clean-up takes as long as a test wants, up to forever. Windows calls it after the program has given
// its exit code, as it did when ffprobe got stuck.
#include <windows.h>

static DWORD time;

__declspec(dllexport) void cleanUpTakes(DWORD msecs) { time = msecs; }

BOOL WINAPI DllMain(HINSTANCE library, DWORD reason, LPVOID ending) {
    (void)library;
    if (reason == DLL_PROCESS_DETACH && ending && time) Sleep(time);
    return TRUE;
}
