#pragma once

#include "Playback.h"
#include "Smoke.h"
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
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
#include <QMap>
#include <QStringList>
#elif defined(Q_OS_MACOS)
#include <libproc.h>
#include <unistd.h>
#include <mach/mach.h>
#elif defined(Q_OS_LINUX)
#include <unistd.h>
#endif

#ifdef Q_OS_WIN
// Temporary diagnostic: count this process's handles by kernel object type.
inline QString soakHandleTypes() {
    struct Name { USHORT length, capacity; wchar_t *text; };
    using Query = LONG (WINAPI *)(HANDLE, int, void *, ULONG, ULONG *);
    const auto query = reinterpret_cast<Query>(reinterpret_cast<void *>(
        GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryObject")));
    if (!query) return {};
    QMap<QString, int> counts;
    alignas(16) char buffer[2048];
    for (quintptr value = 4; value < 0x20000; value += 4) {
        ULONG size = 0;
        // 2 is ObjectTypeInformation, which starts with the type's name.
        if (query(reinterpret_cast<HANDLE>(value), 2, buffer, sizeof(buffer), &size) < 0) continue;
        const auto *name = reinterpret_cast<const Name *>(buffer);
        ++counts[QString::fromWCharArray(name->text, name->length / int(sizeof(wchar_t)))];
    }
    QStringList parts;
    for (auto it = counts.cbegin(); it != counts.cend(); ++it) parts << it.key() + "=" + QString::number(it.value());
    return parts.join(' ');
}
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
};

inline bool runPlaybackSoak(QQuickWindow &window, QQuickItem &root, Playback &player, int seconds,
                            const std::function<void()> &frame, const std::function<bool()> &orientedVideo) {
    auto *shell = qmlContext(&root)->contextProperty("shell").value<QObject *>();
    auto *settings = root.findChild<QQuickItem *>("settingsWindow");
    if (!shell || !settings) return false;
    player.setVideoPolicy("never");
    QElapsedTimer clock;
    clock.start();
    qint64 last = 0, worst = 0;
    int cycles = 0, switches = 0, baseline = -1;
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
        if (!QMetaObject::invokeMethod(settings, "open")) return fail("open settings");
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
        if (!QMetaObject::invokeMethod(settings, "close")) return fail("close settings");
        if (!toggle("toggleFullscreen", "fullscreen", true) || !advance(3.2)
            || !toggle("toggleFullscreen", "fullscreen", false)
            || !toggle("toggleCompact", "compact", true) || !advance(1.)
            || !toggle("toggleCompact", "compact", false)) return false;
        const SoakSample sample;
        ++cycles;
        qInfo() << "SOAK elapsed_ms" << clock.elapsed() << "cycles" << cycles << "switches" << switches
                << "rss_kib" << sample.rssKiB << "fds_or_handles" << sample.resources << "max_tick_ms" << worst;
#ifdef Q_OS_WIN
        qInfo().noquote() << "SOAK handles" << soakHandleTypes() << "gdi" << GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS)
                          << "user" << GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);
#endif
        if (cycles == 4) baseline = sample.resources;
        if (baseline >= 0 && sample.resources > baseline + 128) return fail("resource growth");
        if (cycles >= 2 && clock.elapsed() >= seconds * 1000LL) break;
        player.stepEpisode(cycles % 2 ? 1 : -1);
    } while (true);
    qInfo("PASS playback soak");
    return true;
}
