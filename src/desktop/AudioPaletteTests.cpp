#include "AudioPalette.h"
#include <QPainter>
#include <algorithm>
#include <cstdio>
#include <cstdlib>

int main() {
    bool ok = true;
    const auto check = [&](bool passed, const char *description) {
        if (!passed) std::fprintf(stderr, "FAIL %s\n", description);
        ok &= passed;
    };
    const auto rising = [](const AudioPalette::Ramp &ramp) {
        for (size_t i = 1; i < ramp.size(); ++i)
            if (qGray(ramp[i]) + 1 < qGray(ramp[i - 1])) return false;
        return qGray(ramp.front()) < 20 && qGray(ramp.back()) > 235;
    };
    const auto cover = [](const QColor &left, const QColor &right, int split = 48) {
        QImage image(96, 96, QImage::Format_RGB32);
        image.fill(right);
        QPainter(&image).fillRect(0, 0, split, 96, left);
        return image;
    };

    const auto mono = AudioPalette::fromTheme(Qt::black, Qt::white);
    check(mono.front() == qRgb(0, 0, 0) && mono.back() == qRgb(255, 255, 255) && qRed(mono[128]) == 128,
          "Mono keeps the scene's brightness");
    const QColor paper("#eeece7"), brown("#956329");
    const auto light = AudioPalette::fromTheme(paper, brown);
    check(light.front() == paper.rgb() && std::find(light.begin(), light.end(), brown.rgb()) != light.end() &&
          qGray(light.back()) < qGray(brown.rgb()), "light themes run from the background through the accent");
    const auto flat = AudioPalette::fromTheme(QColor("#19191b"), QColor("#19191b"));
    check(qGray(flat.back()) > 120, "matching theme colors keep the scene visible");

    check(!AudioPalette::fromArtwork({}), "unreadable artwork has no palette");
    const auto orange = AudioPalette::fromArtwork(cover("#ffa500", "#ffa500"));
    check(orange && rising(*orange) && qRed((*orange)[128]) > qBlue((*orange)[128]) + 80, "a single-color cover");
    const auto pair = AudioPalette::fromArtwork(cover("#1030c0", "#ffb020"));
    check(pair && rising(*pair) && qBlue((*pair)[70]) > qRed((*pair)[70]) + 60 &&
          qRed((*pair)[185]) > qBlue((*pair)[185]) + 60, "two-color covers tint shadows and highlights");
    const auto speck = AudioPalette::fromArtwork(cover("#1030c0", "#ffb020", 2));
    check(speck && qRed((*speck)[70]) > qBlue((*speck)[70]), "a small detail does not set the palette");
    for (const auto &shade : {QColor(Qt::black), QColor(Qt::white), QColor("#808280")}) {
        const auto gray = AudioPalette::fromArtwork(cover(shade, shade));
        check(gray && rising(*gray) && std::abs(qRed((*gray)[128]) - qBlue((*gray)[128])) < 3, "colorless covers stay gray");
    }

    QImage scene(2, 1, QImage::Format_RGB32);
    scene.setPixel(0, 0, qRgb(0, 0, 0));
    scene.setPixel(1, 0, qRgb(255, 255, 255));
    AudioPalette::recolor(scene, light);
    check(scene.pixel(0, 0) == light.front() && scene.pixel(1, 0) == light.back(), "recoloring maps each brightness");
    return ok ? 0 : 1;
}
