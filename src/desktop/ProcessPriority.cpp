#include "ProcessPriority.h"
#ifdef Q_OS_WIN
#include <qt_windows.h>
#else
#include <sys/resource.h>
#endif

bool ProcessPriority::lower(qint64 process) {
    if (process <= 0) return false;
#ifdef Q_OS_WIN
    const HANDLE handle = OpenProcess(PROCESS_SET_INFORMATION, FALSE, DWORD(process));
    const bool done = handle && SetPriorityClass(handle, BELOW_NORMAL_PRIORITY_CLASS);
    if (handle) CloseHandle(handle);
    return done;
#else
    return setpriority(PRIO_PROCESS, id_t(process), 10) == 0;
#endif
}
