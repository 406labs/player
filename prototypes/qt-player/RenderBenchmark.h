#pragma once

#include "VideoSurface.h"
#include <QElapsedTimer>
#include <QEventLoop>
#include <QQuickRenderControl>
#include <QQuickWindow>
#include <QTimer>
#include <functional>

// Drive the existing scene only when Quick requests a frame. The throughput
// and wakeups of a forced redraw loop would measure the test harness.
inline bool runRenderBenchmark(QQuickWindow &window, QQuickRenderControl &control, Playback &player,
                               VideoSurface::Counters &stats, const std::function<void()> &frame, int seconds) {
    window.resize(2240, 1488);
    QEventLoop loop;
    QTimer render;
    render.setSingleShot(true);
    const auto request = [&] { if (!render.isActive()) render.start(0); };
    QObject::connect(&control, &QQuickRenderControl::sceneChanged, &loop, request);
    QObject::connect(&control, &QQuickRenderControl::renderRequested, &loop, request);
    QObject::connect(&render, &QTimer::timeout, &loop, frame);
    auto count = [&](const char *key) {
        int64_t value = -1;
        mpv_get_property(player.handle(), key, MPV_FORMAT_INT64, &value);
        return value;
    };
    QElapsedTimer elapsed;
    VideoSurface::Counters start;
    int64_t dropped = 0, decoderDropped = 0;
    double origin = 0;
    QTimer check;
    check.setTimerType(Qt::PreciseTimer);
    QObject::connect(&check, &QTimer::timeout, &loop, [&] {
        if (!player.error.isEmpty() || (elapsed.isValid() && (player.paused || !player.hasVideo))) {
            qCritical() << "Benchmark playback interrupted" << player.error;
            return loop.exit(1);
        }
        if (!elapsed.isValid()) {
            if (player.position < 4 || !stats.newFrames) return;
            start = stats;
            dropped = count("frame-drop-count");
            decoderDropped = count("decoder-frame-drop-count");
            origin = player.position;
            char *decoder = mpv_get_property_string(player.handle(), "hwdec-current");
            qInfo() << "BENCH_READY" << stats.size << "decoder" << decoder << "efficient";
            mpv_free(decoder);
            elapsed.start();
        } else if (elapsed.elapsed() >= seconds * 1000) {
            const qint64 duration = elapsed.elapsed();
            const auto frames = stats.newFrames - start.newFrames;
            qInfo() << "BENCH_RESULT elapsed_ms" << duration << "frames" << frames
                    << "renders" << stats.renders - start.renders << "fps" << frames * 1000. / duration
                    << "dropped" << count("frame-drop-count") - dropped
                    << "decoder_dropped" << count("decoder-frame-drop-count") - decoderDropped;
            loop.exit(frames > 0 && player.position - origin >= seconds - .5 ? 0 : 1);
        }
    });
    QTimer::singleShot(15000, &loop, [&] { if (!elapsed.isValid()) loop.exit(1); });
    check.start(100);
    request();
    return loop.exec(QEventLoop::ExcludeUserInputEvents) == 0;
}
