#pragma once
// Tells where a program that a test waits for is stuck. GitHub's computers are gone before anyone can look.
#include <QCoreApplication>
#include <QProcess>
#include <QStringList>
#ifdef Q_OS_WIN
#include <QLibrary>
#include <qt_windows.h>
#include <dbghelp.h>
#include <tlhelp32.h>
#endif

namespace {
// The functions each of its threads is in, innermost first. Only for Windows, where programs got stuck. Without
// debug information, a function gets the name of the nearest one before it that its library exports.
QStringList whereStuck([[maybe_unused]] qint64 program) {
    QStringList lines;
#ifdef Q_OS_WIN
    QLibrary help("dbghelp");
    const auto initialize = reinterpret_cast<decltype(&SymInitialize)>(help.resolve("SymInitialize"));
    const auto cleanup = reinterpret_cast<decltype(&SymCleanup)>(help.resolve("SymCleanup"));
    const auto walk = reinterpret_cast<decltype(&StackWalk64)>(help.resolve("StackWalk64"));
    const auto table = reinterpret_cast<decltype(&SymFunctionTableAccess64)>(help.resolve("SymFunctionTableAccess64"));
    const auto base = reinterpret_cast<decltype(&SymGetModuleBase64)>(help.resolve("SymGetModuleBase64"));
    const auto symbolAt = reinterpret_cast<decltype(&SymFromAddr)>(help.resolve("SymFromAddr"));
    const auto moduleAt = reinterpret_cast<decltype(&SymGetModuleInfo64)>(help.resolve("SymGetModuleInfo64"));
    if (!initialize || !cleanup || !walk || !table || !base || !symbolAt || !moduleAt) return {"can’t load dbghelp"};
    const HANDLE process = OpenProcess(PROCESS_ALL_ACCESS, FALSE, DWORD(program));
    if (!process) return {"can’t be opened"};
    // One that has ended, with its result still on the way, has no threads.
    DWORD code = 0;
    if (GetExitCodeProcess(process, &code) && code != STILL_ACTIVE) lines << QString("ended with %1").arg(code);
    initialize(process, nullptr, TRUE);
    const HANDLE threads = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    THREADENTRY32 entry{};
    entry.dwSize = sizeof entry;
    for (BOOL more = Thread32First(threads, &entry); more; more = Thread32Next(threads, &entry)) {
        if (entry.th32OwnerProcessID != DWORD(program)) continue;
        const HANDLE thread = OpenThread(THREAD_ALL_ACCESS, FALSE, entry.th32ThreadID);
        if (!thread) continue;
        SuspendThread(thread);
        alignas(16) CONTEXT context{};
        context.ContextFlags = CONTEXT_FULL;
        STACKFRAME64 frame{};
        frame.AddrPC.Mode = frame.AddrFrame.Mode = frame.AddrStack.Mode = AddrModeFlat;
        const bool known = GetThreadContext(thread, &context);
#ifdef Q_PROCESSOR_ARM_64
        constexpr DWORD machine = IMAGE_FILE_MACHINE_ARM64;
        frame.AddrPC.Offset = context.Pc;
        frame.AddrFrame.Offset = context.Fp;
        frame.AddrStack.Offset = context.Sp;
#else
        constexpr DWORD machine = IMAGE_FILE_MACHINE_AMD64;
        frame.AddrPC.Offset = context.Rip;
        frame.AddrFrame.Offset = context.Rbp;
        frame.AddrStack.Offset = context.Rsp;
#endif
        QStringList calls;
        while (known && calls.size() < 40 && walk(machine, process, thread, &frame, &context, nullptr, table, base, nullptr) && frame.AddrPC.Offset) {
            IMAGEHLP_MODULE64 module{};
            module.SizeOfStruct = sizeof module;
            moduleAt(process, frame.AddrPC.Offset, &module);
            alignas(SYMBOL_INFO) char space[sizeof(SYMBOL_INFO) + 256]{};
            auto *symbol = reinterpret_cast<SYMBOL_INFO *>(space);
            symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
            symbol->MaxNameLen = 255;
            DWORD64 offset = 0;
            const bool named = symbolAt(process, frame.AddrPC.Offset, &offset, symbol);
            // The name goes on after the end of its field, which is declared with only one character.
            const auto name = named ? QString::fromLatin1(static_cast<const char *>(symbol->Name)) : QString();
            calls << QString("%1!%2+0x%3").arg(module.ModuleName, name, QString::number(named ? offset : frame.AddrPC.Offset - module.BaseOfImage, 16));
        }
        ResumeThread(thread);
        CloseHandle(thread);
        lines << QString("thread %1: ").arg(entry.th32ThreadID) + calls.join(" < ");
    }
    CloseHandle(threads);
    cleanup(process);
    CloseHandle(process);
#endif
    return lines;
}

// The programs that this one started and that still run: the process, for how long, and what they were asked to do.
// For a check that waits for something in Player that doesn't say which program it's waiting for.
[[maybe_unused]] QStringList stillRunning() {
    const auto own = QString::number(QCoreApplication::applicationPid());
    QProcess list;
#ifdef Q_OS_WIN
    // By its full path, as Player starts it. Its folder isn't in every computer's PATH.
    wchar_t system[MAX_PATH]{};
    GetSystemDirectoryW(system, MAX_PATH);
    list.start(QString::fromWCharArray(system) + "/WindowsPowerShell/v1.0/powershell.exe", {"-NoProfile", "-Command", "Get-CimInstance Win32_Process -Filter 'ParentProcessId=" + own + "' | ForEach-Object {"
        " '{0} " + own + " {1:f0}s {2}' -f $_.ProcessId, ((Get-Date) - $_.CreationDate).TotalSeconds, $_.CommandLine }"});
#else
    list.start("ps", {"-axww", "-o", "pid=,ppid=,etime=,args="});
#endif
    const auto listing = list.processId();
    if (!list.waitForFinished(60000)) return {"can’t list the programs: " + list.errorString()};
    QStringList lines;
    for (const auto &line : QString::fromLocal8Bit(list.readAllStandardOutput()).split('\n', Qt::SkipEmptyParts)) {
        const auto program = line.simplified().split(' ');
        if (program.value(1) != own || program[0].toLongLong() == listing) continue;
        lines << "process " + program[0] + " has been running for " + program.mid(2).join(' ');
        for (const auto &thread : whereStuck(program[0].toLongLong())) lines << "  " + thread;
    }
    if (!lines.isEmpty()) return lines;
    const auto error = QString::fromLocal8Bit(list.readAllStandardError()).simplified();
    return {error.isEmpty() ? "no program is running" : "can’t list the programs: " + error};
}
}
