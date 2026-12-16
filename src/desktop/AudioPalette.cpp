#include "AudioPalette.h"
#include "MediaExtraction.h"
#include <algorithm>
#include <cmath>

namespace {
double brightness(const QColor &color) { return qGray(color.rgb()) / 255.; }

QColor mix(const QColor &from, const QColor &to, double amount) {
    const auto channel = [amount](int a, int b) { return int(std::lround(a + (b - a) * amount)); };
    return QColor(channel(from.red(), to.red()), channel(from.green(), to.green()), channel(from.blue(), to.blue()));
}

// Keep the hue but move to an exact brightness, so the ramp always runs from dark to light.
QColor shade(const QColor &color, double target) {
    const double current = brightness(color);
    if (target <= current) return mix(Qt::black, color, current > 0 ? target / current : 0);
    return mix(color, Qt::white, (target - current) / (1 - current));
}

AudioPalette::Ramp blend(const QList<std::pair<double, QColor>> &stops) {
    AudioPalette::Ramp ramp;
    int next = 1;
    for (int i = 0; i < int(ramp.size()); ++i) {
        const double at = i / 255.;
        while (next + 1 < stops.size() && at > stops[next].first) ++next;
        const auto &[start, from] = stops[next - 1];
        const auto &[end, to] = stops[next];
        ramp[i] = mix(from, to, end > start ? std::clamp((at - start) / (end - start), 0., 1.) : 1).rgb();
    }
    return ramp;
}
}

AudioPalette::~AudioPalette() {
    MediaExtraction::stop(decoder);
}

AudioPalette::Ramp AudioPalette::fromTheme(const QColor &background, const QColor &accent) {
    // Dark parts of a scene take the background. Continue past accents close to
    // it, or a muted theme would flatten the scene.
    const double from = brightness(background);
    const double reach = std::clamp(std::abs(brightness(accent) - from), .4, 1.);
    const QColor ink = from < .5 ? Qt::white : Qt::black;
    return blend({{0, background}, {reach, accent}, {1, mix(accent, ink, 1 - reach)}});
}

std::optional<AudioPalette::Ramp> AudioPalette::fromArtwork(const QImage &image) {
    if (image.isNull()) return std::nullopt;
    const auto pixels = image.scaled(48, 48, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                            .convertToFormat(QImage::Format_RGB32);
    struct Hue { double weight = 0, red = 0, green = 0, blue = 0; };
    std::array<Hue, 12> hues;
    double total = 0;
    for (int y = 0; y < pixels.height(); ++y) {
        for (int x = 0; x < pixels.width(); ++x) {
            const QColor color = pixels.pixelColor(x, y);
            const int high = std::max({color.red(), color.green(), color.blue()});
            const double chroma = (high - std::min({color.red(), color.green(), color.blue()})) / 255.;
            // Ignore compression noise in black-and-white covers.
            if (chroma < .08) continue;
            auto &hue = hues[(color.hsvHue() + 15) / 30 % hues.size()];
            hue.weight += chroma;
            hue.red += chroma * color.red();
            hue.green += chroma * color.green();
            hue.blue += chroma * color.blue();
            total += chroma;
        }
    }
    QColor shadow(128, 128, 128), light(shadow);
    if (total > pixels.width() * pixels.height() * .01) {
        const auto average = [](const Hue &hue) {
            return QColor(int(hue.red / hue.weight), int(hue.green / hue.weight), int(hue.blue / hue.weight));
        };
        const int count = int(hues.size());
        const int first = int(std::max_element(hues.begin(), hues.end(), [](const Hue &a, const Hue &b) {
            return a.weight < b.weight;
        }) - hues.begin());
        // Use a second color only when it is prominent and clearly different.
        int second = first;
        for (int i = 0; i < count; ++i) {
            const int distance = std::abs(i - first);
            if (std::min(distance, count - distance) < 2 || hues[i].weight < hues[first].weight * .15) continue;
            if (second == first || hues[i].weight > hues[second].weight) second = i;
        }
        shadow = average(hues[first]);
        light = average(hues[second]);
        if (brightness(shadow) > brightness(light)) std::swap(shadow, light);
    }
    return blend({{0, shade(shadow, .04)}, {.35, shade(shadow, .33)}, {.7, shade(light, .68)}, {1, shade(light, .97)}});
}

void AudioPalette::recolor(QImage &scene, const Ramp &ramp) {
    for (int y = 0; y < scene.height(); ++y) {
        auto *row = reinterpret_cast<QRgb *>(scene.scanLine(y));
        for (int x = 0; x < scene.width(); ++x) row[x] = ramp[qGray(row[x])];
    }
}

void AudioPalette::setSource(const QString &value) {
    if (value == choice) return;
    choice = value;
    refresh();
}

void AudioPalette::setCover(const QString &value) {
    if (value == file) return;
    file = value;
    refresh();
}

void AudioPalette::setBackground(const QColor &value) {
    if (value == base) return;
    base = value;
    refresh();
}

void AudioPalette::setAccent(const QColor &value) {
    if (value == tint) return;
    tint = value;
    refresh();
}

QString AudioPalette::active() const {
    return colors ? choice : QStringLiteral("original");
}

void AudioPalette::refresh() {
    if (choice == "artwork" && file != loadedFile) {
        loadedFile = file;
        MediaExtraction::stop(decoder);
        if (file.isEmpty()) artwork.reset();
        else {
            // Keep the previous track's colors until these are ready.
            constexpr int size = 48;
            MediaExtraction::extract(this, decoder, {"-i", file, "-map", "0:v:0", "-frames:v", "1",
                "-vf", QString("scale=%1:%1:flags=area").arg(size), "-pix_fmt", "rgb24", "-f", "rawvideo", "pipe:1"},
                [this](const QByteArray &rgb) {
                    artwork = rgb.size() == size * size * 3
                        ? fromArtwork(QImage(reinterpret_cast<const uchar *>(rgb.constData()), size, size, size * 3,
                                             QImage::Format_RGB888))
                        : std::nullopt;
                    refresh();
                }, 10000);
        }
    }
    if (choice == "theme") colors = fromTheme(base, tint);
    else if (choice == "artwork") colors = artwork;
    else colors.reset();
    emit changed();
}
