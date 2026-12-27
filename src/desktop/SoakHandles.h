#pragma once

#include <QMap>
#include <QString>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <tlhelp32.h>
#include <vector>
#endif

// Helps to explain a step in the number of Player's open handles. Empty except on Windows.
struct SoakHandles {
    // Player's own, by kind, such as Event, File or Thread. Sockets are files.
    QMap<QString, int> kinds;
    // How many each other process has. If they step at the same time, the cause isn't in Player.
    QMap<QString, int> others;
    // All of Player's, counted together with fileTypeKeys. -1 when it isn't known.
    int total = -1;
    int fileTypeKeys = 0;

    // Whether a registry key describes a file or link type. GLib, which mpv and FFmpeg use, opens a few hundred of
    // these. When an app is installed or changed it opens them again and leaves the old ones open, which has nothing
    // to do with playback. https://github.com/406labs/player/issues/369
    static bool isFileType(const QString &path) {
        const auto whole = path + '\\';
        return whole.contains("\\Classes\\", Qt::CaseInsensitive) || whole.contains("_Classes\\", Qt::CaseInsensitive);
    }
    // The handles that the soak limits.
    int counted(int all) const { return total < 0 ? all : total - fileTypeKeys; }

    static QMap<QString, int> changes(const QMap<QString, int> &before, const QMap<QString, int> &after) {
        QMap<QString, int> changes = after;
        for (auto it = before.cbegin(); it != before.cend(); ++it) changes[it.key()] -= it.value();
        changes.removeIf([](QMap<QString, int>::iterator it) { return it.value() == 0; });
        return changes;
    }
    // Processes that ran both times and changed by a lot.
    static QMap<QString, int> steps(const QMap<QString, int> &before, const QMap<QString, int> &after, int least) {
        QMap<QString, int> steps;
        for (auto it = after.cbegin(); it != after.cend(); ++it)
            if (before.contains(it.key()) && qAbs(it.value() - before[it.key()]) >= least) steps[it.key()] = it.value() - before[it.key()];
        return steps;
    }

    static SoakHandles now() {
        SoakHandles now;
#ifdef Q_OS_WIN
        now.readKinds();
        const auto processes = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (processes == INVALID_HANDLE_VALUE) return now;
        PROCESSENTRY32W entry{};
        entry.dwSize = sizeof(entry);
        for (bool more = Process32FirstW(processes, &entry); more; more = Process32NextW(processes, &entry)) {
            if (entry.th32ProcessID == GetCurrentProcessId()) continue;
            const auto process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID);
            if (!process) continue;
            DWORD count = 0;
            if (GetProcessHandleCount(process, &count))
                now.others[QString::fromWCharArray(entry.szExeFile) + ' ' + QString::number(entry.th32ProcessID)] = int(count);
            CloseHandle(process);
        }
        CloseHandle(processes);
#endif
        return now;
    }
private:
#ifdef Q_OS_WIN
    void readKinds() {
        // Windows documents these two calls only in part, so their structures aren't in its headers.
        struct Entry { HANDLE handle; ULONG_PTR handles, pointers; ULONG access, type, attributes, reserved; };
        struct Snapshot { ULONG_PTR count, reserved; Entry entries[1]; };
        struct TypeName { USHORT length, capacity; const wchar_t *text; };
        using Query = LONG(NTAPI *)(HANDLE, int, void *, ULONG, ULONG *);
        const auto ntdll = GetModuleHandleW(L"ntdll.dll");
        const auto process = reinterpret_cast<Query>(GetProcAddress(ntdll, "NtQueryInformationProcess"));
        const auto object = reinterpret_cast<Query>(GetProcAddress(ntdll, "NtQueryObject"));
        std::vector<ULONG_PTR> data(1 << 17);
        ULONG used = 0;
        if (!process || !object || process(GetCurrentProcess(), 51, data.data(), ULONG(data.size() * sizeof(data[0])), &used) < 0) return;
        const auto *snapshot = reinterpret_cast<const Snapshot *>(data.data());
        QMap<ULONG, QString> names;
        for (ULONG_PTR i = 0; i < snapshot->count; ++i) {
            const auto &entry = snapshot->entries[i];
            auto &name = names[entry.type];
            ULONG_PTR text[128];
            if (name.isEmpty() && object(entry.handle, 2, text, sizeof(text), &used) >= 0) {
                const auto *type = reinterpret_cast<const TypeName *>(text);
                name = QString::fromWCharArray(type->text, type->length / 2);
            }
            ++kinds[name.isEmpty() ? QString::number(entry.type) : name];
            ULONG_PTR path[512];
            if (name == "Key" && object(entry.handle, 1, path, sizeof(path), &used) >= 0) {
                const auto *full = reinterpret_cast<const TypeName *>(path);
                fileTypeKeys += isFileType(QString::fromWCharArray(full->text, full->length / 2));
            }
        }
        total = int(snapshot->count);
    }
#endif
};
