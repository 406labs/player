#include "ProcessPriority.h"
#ifdef Q_OS_WIN
#include <qt_windows.h>
#else
#include <csignal>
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

bool ProcessPriority::hold(qint64 process, bool on) {
    if (process <= 0) return false;
#ifdef Q_OS_WIN
    // Windows only has this for debuggers, in a library that every program has loaded.
    using Change = LONG (NTAPI *)(HANDLE);
    static const auto library = GetModuleHandleW(L"ntdll.dll");
    static const auto suspend = reinterpret_cast<Change>(reinterpret_cast<void *>(GetProcAddress(library, "NtSuspendProcess")));
    static const auto resume = reinterpret_cast<Change>(reinterpret_cast<void *>(GetProcAddress(library, "NtResumeProcess")));
    const auto change = on ? suspend : resume;
    const HANDLE handle = change ? OpenProcess(PROCESS_SUSPEND_RESUME, FALSE, DWORD(process)) : nullptr;
    const bool done = handle && change(handle) >= 0;
    if (handle) CloseHandle(handle);
    return done;
#else
    return kill(pid_t(process), on ? SIGSTOP : SIGCONT) == 0;
#endif
}
