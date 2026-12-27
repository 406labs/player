#pragma once

#include "Playback.h"
#include "Smoke.h"
#include "SoakLimit.h"
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QMap>
#include <QMouseEvent>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QThread>
#include <cmath>
#include <functional>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <psapi.h>
#include <vector>
#elif defined(Q_OS_MACOS)
#include <libproc.h>
#include <unistd.h>
#include <mach/mach.h>
#elif defined(Q_OS_LINUX)
#include <unistd.h>
#endif

// Sample at the same point in each iteration, outside Settings and PiP.
struct SoakSample {
    qint64 rssKiB = -1;
    int resources = -1;

    SoakSample() {
#ifdef Q_OS_WIN
        PROCESS_MEMORY_COUNTERS counters{};
        DWORD handles = 0;
        if (GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)))
            rssKiB = counters.WorkingSetSize / 1024;
        if (GetProcessHandleCount(GetCurrentProcess(), &handles)) resources = int(handles);
#elif defined(Q_OS_MACOS)
        mach_task_basic_info_data_t info{};
        mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
        if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO, reinterpret_cast<task_info_t>(&info), &count) == KERN_SUCCESS)
            rssKiB = info.resident_size / 1024;
        proc_fdinfo fds[1024];
        const int bytes = proc_pidinfo(getpid(), PROC_PIDLISTFDS, 0, fds, sizeof(fds));
        if (bytes > 0) resources = bytes / sizeof(proc_fdinfo);
#elif defined(Q_OS_LINUX)
        resources = QDir("/proc/self/fd").entryList(QDir::AllEntries | QDir::NoDotAndDotDot).size();
        QFile stat("/proc/self/statm");
        if (stat.open(QIODevice::ReadOnly))
            rssKiB = stat.readLine().split(' ').value(1).toLongLong() * sysconf(_SC_PAGESIZE) / 1024;
#endif
    }

    // Counts Player's open handles by kind, such as Event, File or Thread. Sockets are files. Empty except on Windows.
    static QMap<QString, int> kinds() {
        QMap<QString, int> kinds;
#ifdef Q_OS_WIN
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
        if (!process || !object || process(GetCurrentProcess(), 51, data.data(), ULONG(data.size() * sizeof(data[0])), &used) < 0) return kinds;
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
        }
#endif
        return kinds;
    }
};

inline bool runPlaybackSoak(QQuickWindow &window, QQuickItem &root, Playback &player, int seconds,
                            const std::function<void()> &frame, const std::function<bool()> &orientedVideo) {
    auto *shell = qmlContext(&root)->contextProperty("shell").value<QObject *>();
    if (!shell) return false;
    player.setVideoPolicy("never");
    QElapsedTimer clock;
    clock.start();
    qint64 last = 0, worst = 0;
    int cycles = 0, switches = 0;
    SoakLimit limit;
    QMap<QString, int> kinds;
    auto fail = [&](const char *step) {
        qCritical() << "FAIL soak" << step << "cycle" << cycles << "elapsed_ms" << clock.elapsed()
                    << "position" << player.position << "max_tick_ms" << worst << player.error;
        return false;
    };
    auto wait = [&](const char *step, auto ready) {
        const auto start = clock.elapsed();
        do {
            processSmokeEvents();
            frame();
            const auto now = clock.elapsed();
            worst = qMax(worst, now - last);
            last = now;
            if (worst >= 2000 || !player.error.isEmpty()) return fail(step);
            if (ready()) return true;
            QThread::msleep(20);
        } while (clock.elapsed() - start < 6000);
        return fail(step);
    };
    auto advance = [&](double duration) {
        const double start = player.position;
        return wait("playback", [&] { return !player.paused && player.position >= start + duration; });
    };
    auto toggle = [&](const char *method, const char *property, bool expected) {
        if (!QMetaObject::invokeMethod(shell, method)) return fail(method);
        return wait(method, [&] { return root.property(property).toBool() == expected && orientedVideo(); });
    };
    do {
        if (!wait("episode", [&] {
            return player.loaded && player.hasVideo && player.episodes.size() == 2
                && player.episode == cycles % 2 && !player.paused && orientedVideo();
        })) return false;
        const double target = 0.25 + (cycles % 5) * .375;
        player.seek(target);
        if (!wait("seek", [&] { return std::abs(player.position - target) < .15; })) return false;
        if (!advance(.25)) return false;
        player.requestPreview(7.125);
        if (!wait("preview", [&] {
            return !player.preview.isEmpty() && !player.previewApproximate && player.previewUsec == 7125000;
        })) return false;
        player.clearPreview();
        for (int width : {538, 725, 801, 880}) {
            window.resize(width, 546);
            processSmokeEvents();
            if (!orientedVideo()) return fail("resize");
        }
        if (!QMetaObject::invokeMethod(&root, "openSettings")) return fail("open settings");
        for (auto name : {"controllerSettings", "generalSettings", "videoSettings", "audioSettings",
                          "subtitleSettings", "onlineSettings", "tvmazeSettings", "appearanceSettings"}) {
            auto *item = root.findChild<QQuickItem *>(name);
            if (!item || !item->isVisible()) return fail(name);
            const auto point = item->mapToScene(item->boundingRect().center());
            for (auto type : {QEvent::MouseMove, QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
                QMouseEvent event(type, point, point, window.mapToGlobal(point),
                                  type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                                  type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
                QCoreApplication::sendEvent(&window, &event);
            }
            if (!wait(name, [&] { return item->property("chosen").toBool(); })) return false;
            ++switches;
        }
        if (!QMetaObject::invokeMethod(&root, "closeSettings")) return fail("close settings");
        if (!toggle("toggleFullscreen", "fullscreen", true) || !advance(3.2)
            || !toggle("toggleFullscreen", "fullscreen", false)
            || !toggle("toggleCompact", "compact", true) || !advance(1.)
            || !toggle("toggleCompact", "compact", false)) return false;
        const SoakSample sample;
        ++cycles;
        qInfo() << "SOAK elapsed_ms" << clock.elapsed() << "cycles" << cycles << "switches" << switches
                << "rss_kib" << sample.rssKiB << "fds_or_handles" << sample.resources << "max_tick_ms" << worst;
        const auto verdict = limit.add(sample.resources);
        if (limit.measured()) kinds = SoakSample::kinds();
        if (limit.undecided()) {
            auto added = SoakSample::kinds();
            for (auto kind = kinds.cbegin(); kind != kinds.cend(); ++kind) added[kind.key()] -= kind.value();
            added.removeIf([](const auto &kind) { return kind.value() == 0; });
            qWarning() << "SOAK over the limit of" << limit.limit() << "in cycle" << cycles << "with" << sample.resources;
            if (!added.isEmpty()) qWarning() << "SOAK handles by kind since cycle 4:" << added;
        }
        if (verdict == SoakLimit::Leak) return fail("resource growth");
        if (verdict == SoakLimit::Back)
            qWarning() << "SOAK spike: back under the limit of" << limit.limit() << "in cycle" << cycles << "with" << sample.resources;
        if (cycles >= 2 && clock.elapsed() >= seconds * 1000LL && !limit.undecided()) break;
        player.stepEpisode(cycles % 2 ? 1 : -1);
    } while (true);
    qInfo("PASS playback soak");
    return true;
}
