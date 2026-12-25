#include "SystemMemory.h"
#if defined(Q_OS_MACOS)
#include <mach/mach.h>
#elif defined(Q_OS_WIN)
#include <windows.h>
#elif defined(Q_OS_LINUX)
#include <QFile>
#endif

qint64 SystemMemory::available() {
#if defined(Q_OS_MACOS)
    vm_statistics64_data_t stats{};
    mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;
    vm_size_t page = 0;
    const auto host = mach_host_self();
    const bool ok = host_page_size(host, &page) == KERN_SUCCESS &&
        host_statistics64(host, HOST_VM_INFO64, reinterpret_cast<host_info64_t>(&stats), &count) == KERN_SUCCESS;
    mach_port_deallocate(mach_task_self(), host);
    // Inactive pages are given up, or compressed, when a program needs them.
    return ok ? (qint64(stats.free_count) + stats.inactive_count + stats.purgeable_count) * qint64(page) : -1;
#elif defined(Q_OS_WIN)
    MEMORYSTATUSEX state{};
    state.dwLength = sizeof(state);
    return GlobalMemoryStatusEx(&state) ? qint64(state.ullAvailPhys) : -1;
#elif defined(Q_OS_LINUX)
    QFile file("/proc/meminfo");
    if (!file.open(QFile::ReadOnly)) return -1;
    for (const auto &line : file.readAll().split('\n'))
        if (line.startsWith("MemAvailable:")) return line.mid(13).simplified().split(' ').first().toLongLong() * 1024;
    return -1;
#else
    return -1;
#endif
}
