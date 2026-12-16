#include "AudioVisualizer.h"
#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <cmath>
#include <random>

namespace {
constexpr double pi = 3.141592653589793;

void circle(QPainter &p, double x, double y, double radius, const QBrush &brush) {
    p.setPen(Qt::NoPen);
    p.setBrush(brush);
    p.drawEllipse(QPointF(x, y), radius, radius);
}

// The scene spans 500 logical units vertically. Keep the shore and the sun
// centered while extending the landscape out to the sides of wide windows.
void horizon(QPainter &p, double width, double time, const AudioSpectrum &sound) {
    std::minstd_rand random(287);
    auto unit = [&] { return double(random()) / random.max(); };
    const double edge = width / 2;
    constexpr int shore = 246;
    QLinearGradient sky(0, 0, 0, shore);
    sky.setColorAt(0, QColor("#110f32"));
    sky.setColorAt(.25, QColor("#512875"));
    sky.setColorAt(.5, QColor("#a33e81"));
    sky.setColorAt(.75, QColor("#f36165"));
    sky.setColorAt(1, QColor("#ffc984"));
    p.fillRect(QRectF(-edge, 0, width, shore), sky);
    QRadialGradient glow(0, 206, 290);
    glow.setColorAt(0, QColor("#deff804d"));
    glow.setColorAt(1, QColor("#00ff804d"));
    p.fillRect(QRectF(-edge, 0, width, shore), glow);
    for (int i = 0; i < 110; ++i) {
        const double x = (unit() - .5) * width, y = unit() * 160;
        const int alpha = int(96 + 50 * std::sin(time * 1.5 + i));
        circle(p, x, y, .3 + unit() * .9, QColor(255, 225, 206, alpha));
    }
    const double radius = 93 + 10 * sound.bass;
    QLinearGradient sun(0, 168 - radius, 0, 168 + radius);
    sun.setColorAt(0, QColor("#fff9b1"));
    sun.setColorAt(.35, QColor("#ffcc65"));
    sun.setColorAt(.72, QColor("#ff7849"));
    sun.setColorAt(1, QColor("#ff4166"));
    p.save();
    QPainterPath disk;
    disk.addEllipse(QPointF(0, 168), radius, radius);
    p.setClipPath(disk);
    p.fillRect(QRectF(-radius, 0, 2 * radius, 173), sun);
    for (int i = 0; i < 8; ++i)
        p.fillRect(QRectF(-radius, 174 + i * 10, 2 * radius, 8.6 - i * .73), sun);
    p.restore();

    const QColor mountains[] = {"#b44863", "#7c3263", "#482459", "#251c44", "#15152e"};
    for (int side : {-1, 1}) {
        for (int n = 0; n < 5; ++n) {
            const double root = 33 + n * 33, phase = unit() * 20;
            QPainterPath range;
            range.moveTo(side * root, shore);
            for (int i = 1; root + (i - 1) * 8 < edge; ++i) {
                const double x = root + i * 8;
                const double ridge = 17 * std::sin(x * .027 + phase) + 8 * std::cos(x * .052 + n)
                    + unit() * 12 + 12 * n - 14 - 12 * sound.bands[(i + 5 * n) % sound.bands.size()];
                const double y = shore - (x - root) * (.24 + n * .038) + std::min(1., i / 22.) * ridge;
                range.lineTo(side * x, std::min(y, double(shore)));
            }
            p.strokePath(range, QPen(QColor("#93ff94a3"), 1.5));
            range.lineTo(side * (edge + 8), shore);
            p.fillPath(range, mountains[n]);
        }
    }

    QLinearGradient water(0, shore, 0, 435);
    water.setColorAt(0, QColor("#a84b78"));
    water.setColorAt(.25, QColor("#492c6a"));
    water.setColorAt(.65, QColor("#251b49"));
    water.setColorAt(1, QColor("#090919"));
    p.fillRect(QRectF(-edge, shore, width, 500 - shore), water);
    p.fillRect(QRectF(-70, shore, 140, 1.4), QColor("#ffe599"));
    for (int i = 0; i < 145; ++i) {
        const double z = std::fmod(unit() + time * .1, 1.);
        const double x = (unit() - .5) * width;
        p.fillRect(QRectF(x, shore + 2 + z * z * 242, (10 + unit() * 55) * (.4 + z), .8 + z),
                   QColor(i % 3 ? "#75101133" : "#40d773ab"));
    }
    for (int i = 0; i < 130; ++i) {
        const double z = std::fmod(i / 130. + time * .1, 1.);
        const double x = (unit() - .5) * (128 + 115 * z) * (.68 + .38 * std::sin(time * 2 + i * .24));
        const double len = (10 + unit() * 83) * (1 - z * .5) * (.62 + .8 * sound.level);
        QLinearGradient light(x - len / 2, 0, x + len / 2, 0);
        light.setColorAt(0, QColor("#00ff7959"));
        light.setColorAt(.5, QColor(255, i % 4 ? 187 : 237, 105, int(220 * (1 - z))));
        light.setColorAt(1, QColor("#00fc6159"));
        p.fillRect(QRectF(x - len / 2, shore + 2 + z * z * 240, len, .9 + z * 2 + 1.8 * sound.bass), light);
    }
    for (int side : {-1, 1}) {
        for (int n = 0; n < 3; ++n) {
            QPainterPath land;
            land.moveTo(side * edge, 220 + n * 37);
            for (int j = 0; j <= 42; ++j)
                land.lineTo(side * edge * (1 - j * (.69 - n * .07) / 42),
                            220 + j * 1.22 + n * 44 + 6 * std::sin(j * .28 + n) + 4 * unit());
            land.lineTo(side * edge, 300 + n * 65);
            p.fillPath(land, mountains[n + 2].darker(165));
        }
    }
}

void jellyfish(QPainter &p, double width, double time, const AudioSpectrum &sound) {
    const double phase = pi * time / 10;
    const double treble = *std::max_element(sound.bands.begin() + 24, sound.bands.end());
    // Reuse the same particles and strands at every playhead position, including after a seek.
    std::minstd_rand random(234725);
    auto unit = [&] { return double(random()) / random.max(); };
    auto glow = [&](double x, double y, double radius, QColor color) {
        QRadialGradient halo(x, y, radius);
        halo.setColorAt(0, color);
        color.setAlpha(0);
        halo.setColorAt(1, color);
        circle(p, x, y, radius, halo);
    };
    auto curve = [&](int steps, const QBrush &ink, double thickness, auto point) {
        QPainterPath path(point(0.));
        for (int i = 1; i <= steps; ++i) path.lineTo(point(double(i) / steps));
        p.strokePath(path, QPen(ink, thickness));
    };

    QRadialGradient sea(-30, -70, 625);
    sea.setColorAt(0, QColor("#125477"));
    sea.setColorAt(.25, QColor("#0b2e52"));
    sea.setColorAt(.5, QColor("#051632"));
    sea.setColorAt(.75, QColor("#020717"));
    sea.setColorAt(1, QColor("#020514"));
    p.fillRect(QRectF(-width / 2, 0, width, 500), sea);
    QLinearGradient shaft(0, 0, 0, 340);
    shaft.setColorAt(0, QColor("#0b5bcffe"));
    shaft.setColorAt(1, QColor("#005bcffe"));
    p.setPen(Qt::NoPen);
    p.setBrush(shaft);
    for (int i = 0; i < 9; ++i) {
        const double x = (unit() - .6) * width, spread = 22 + 68 * unit();
        p.drawPolygon(QPolygonF{{x, 0}, {x + spread, 0}, {x + spread + 256, 460}, {x + 108, 460}});
    }
    for (int i = 0; i < 190; ++i) {
        const double x = (unit() - .5) * width + 9 * std::sin(phase * 2 + i);
        const double drift = unit() - time * (i % 3 ? .05 : .1);
        const double y = 500 * (drift - std::floor(drift));
        const double r = .3 + 2 * std::pow(unit(), 4);
        const int alpha = int(38 + 143 * unit());
        if (r > 1.25) glow(x, y, r * 5, QColor(72, 205, 255, alpha / 3));
        circle(p, x, y, r, QColor(139, 248, 255, alpha));
    }

    // Contract the bell and lift it on bass notes. The trailing strands lag behind the rim.
    const double fit = std::min(1., width / 370);
    p.translate(22 * fit * std::sin(phase), 165 + 9 * std::sin(3 * phase) - 10 * sound.bass);
    p.rotate(9 * std::sin(phase * 2) - 8.5);
    const double pulse = 1 + .04 * std::cos(phase * 8) + .068 * sound.bass;
    p.scale(fit * pulse, fit / pulse);
    glow(0, -26, 200, QColor("#422f87ff"));
    p.setCompositionMode(QPainter::CompositionMode_Plus);
    for (int i = 0; i < 49; ++i) {
        const double fraction = i / 24. - 1, root = 104 * fraction;
        const double length = 98 + unit() * 216, sway = 12 + unit() * 30;
        const double offset = phase * 4 + unit() * 2 * pi;
        QLinearGradient strand(0, 0, 0, length);
        strand.setColorAt(0, QColor("#ae78f5ff"));
        strand.setColorAt(.5, QColor(i % 2 ? "#99985eff" : "#aa507fff"));
        strand.setColorAt(1, QColor("#001b6eb4"));
        curve(36, strand, .44 + unit() * 1.1, [&](double t) {
            const double wave = sway * std::sin(t * 6 - offset) + 43 * std::sin(t * 4 + phase * 2)
                + 11 * sound.mid * std::sin(t * 10 + i);
            return QPointF(root * (1 - t * .3) + t * wave, t * length - 5 + 10 * fraction * fraction);
        });
    }
    for (int arm = -2; arm <= 2; ++arm) {
        const double length = 220 - std::abs(arm) * 22 + std::cos(arm * 16) * 33;
        QLinearGradient ribbon(0, 0, 0, length);
        ribbon.setColorAt(0, QColor("#6d80efff"));
        ribbon.setColorAt(.5, QColor("#55854cff"));
        ribbon.setColorAt(1, QColor("#0041dfff"));
        for (int i = 0; i < 7; ++i) {
            curve(48, ribbon, 1.25, [&](double t) {
                const double twist = t * 20 + 3 * arm - phase * 5;
                const double x = 22 * arm + 21 * std::sin(t * 7 - phase * 2 + arm * .7)
                    + (1 - t) * 18 * std::cos(twist + i * .14) + t * 36 * std::sin(t * 5 + phase * 2);
                return QPointF(x, t * length + 8 * std::sin(twist + i * .34));
            });
        }
    }

    p.setCompositionMode(QPainter::CompositionMode_SourceOver);
    constexpr double radius = 117;
    const double height = 102 + 11 * sound.level;
    auto rim = [phase](double x) {
        return 9 + 8 * std::cos(x * 4.8) + 5 * std::cos(x * 24 + phase * 5) + 3 * std::sin(x * 43 + phase * 4);
    };
    QPainterPath bell(QPointF(-radius, rim(-1)));
    for (int i = 0; i <= 82; ++i) {
        const double a = i * pi / 82;
        bell.lineTo(-radius * std::cos(a), 12 - height * std::pow(std::max(0., std::sin(a)), 1.24));
    }
    for (int i = 45; i >= -45; --i) bell.lineTo(radius * i / 45, rim(i / 45.));
    bell.closeSubpath();
    QRadialGradient glass(-19, -9, 119);
    glass.setColorAt(0, QColor("#787023b8"));
    glass.setColorAt(.25, QColor("#bf4a1592"));
    glass.setColorAt(.5, QColor("#e51543a6"));
    glass.setColorAt(.75, QColor("#f21c9de5"));
    glass.setColorAt(1, QColor("#83fbff"));
    p.fillPath(bell, glass);
    p.strokePath(bell, QPen(QColor("#99ffff"), 2));

    p.setCompositionMode(QPainter::CompositionMode_Plus);
    for (int i = -18; i <= 18; ++i) {
        const double f = i / 18., x = std::sin(f * 1.54), end = rim(x);
        curve(28, QColor(i % 4 ? "#61406bd0" : "#ab317bb4"), i % 4 ? .66 : 1.65, [&](double t) {
            return QPointF(x * radius * std::sin(t * pi / 2) + 5 * std::sin(t * 6 + f * 7) * std::sin(t * pi),
                           11 - height * std::pow(std::cos(t * pi / 2), 1.3) + t * (end - 11));
        });
    }
    for (int i = 0; i < 9; ++i) {
        const double f = i / 8.;
        curve(72, QColor("#6e61caff"), 1, [&](double t) {
            const double x = 2 * t - 1;
            return QPointF(radius * x, rim(x) + f * 7 - 2 + 3 * std::sin(f * 3 + t * 30));
        });
    }
    for (int i = 0; i < 340; ++i) {
        const double x = unit() * 2 - 1;
        const double y = rim(x) - std::pow(unit(), 3) * height * std::sqrt(1 - x * x) * .85;
        const double r = .22 + std::pow(unit(), 3) * (1.65 + 2 * treble);
        circle(p, radius * x, y, r, QColor(i % 2 ? "#c98cb8ff" : "#996373da"));
    }
    for (int i = 0; i < 4; ++i) {
        p.save();
        p.translate((i - 1.5) * 23, -26 + 6 * std::cos(i * 2));
        p.rotate(18 * std::sin(i * 4 + phase * 2));
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor("#80fd84f1"), 2.8));
        p.drawEllipse(QPointF(), 11., 19. + 5 * sound.mid);
        glow(0, 0, 30, QColor("#66e144f9"));
        p.restore();
    }
}

void orbit(QPainter &p, double width, double time, const AudioSpectrum &sound) {
    QRadialGradient space(0, 213, 365);
    space.setColorAt(0, QColor("#483c78"));
    space.setColorAt(.55, QColor("#1c1636"));
    space.setColorAt(1, QColor("#090817"));
    p.fillRect(QRectF(-width / 2, 0, width, 500), space);
    p.translate(0, 213);
    const double scale = std::min(1., width / 480.);
    p.scale(scale, scale);
    constexpr int radius = 131;
    for (int i = 0; i < 156; ++i) {
        const double angle = 2 * pi * i / 156;
        const int bin = int(15.5 * (1 - std::cos(angle * 3)));
        const double length = 5 + 50 * sound.bands[bin];
        const QPointF ray(std::cos(angle), std::sin(angle));
        p.setPen(QPen(QColor(i % 3 ? "#c6b8a7ff" : "#ede5ff"), 3, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(ray * (radius + 10), ray * (radius + 10 + length));
    }
    circle(p, 0, 0, radius + 2, QColor("#e1deff"));
    QConicalGradient vinyl(0, 0, 12);
    const QColor colors[] = {"#101324", "#41405b", "#161528", "#0e0e17", "#393753",
                             "#101324", "#434364", "#17172c", "#353654", "#101324"};
    for (int i = 0; i < 10; ++i) vinyl.setColorAt(i / 9., colors[i]);
    circle(p, 0, 0, radius, vinyl);
    p.setBrush(Qt::NoBrush);
    for (int i = 0; i < 30; ++i) {
        const double r = radius - 5 - 2.5 * i;
        p.setPen(QPen(QColor(i % 7 ? "#42b9b5ff" : "#131225"), .9));
        p.drawEllipse(QPointF(), r, r);
    }
    p.rotate(std::fmod(time * 90, 360.));
    QLinearGradient label(-36, -36, 36, 36);
    label.setColorAt(0, QColor("#fceaca"));
    label.setColorAt(.5, QColor("#ff9367"));
    label.setColorAt(1, QColor("#b46cb9"));
    circle(p, 0, 0, 48, label);
    for (int i = -6; i <= 6; ++i) {
        const double x = std::sqrt(46 * 46 - i * i * 49);
        p.fillRect(QRectF(-x, i * 7, x * 2, 1.3), QColor("#594c1f51"));
    }
    circle(p, 0, 0, 13, QColor("#ffd4b2"));
    circle(p, 0, 0, 5, QColor("#21162f"));
    circle(p, 0, -34, 5, QColor("#563557"));
}

void mixtape(QPainter &p, double width, double time, double progress, const QString &title,
             const AudioSpectrum &sound, double gain, bool playing) {
    QRadialGradient desk(0, 125, 590);
    desk.setColorAt(0, QColor("#584335"));
    desk.setColorAt(.55, QColor("#2c231e"));
    desk.setColorAt(1, QColor("#0d0c0d"));
    p.fillRect(QRectF(-width / 2, 0, width, 500), desk);
    const double scale = std::min(1., width / 610.);
    p.translate(0, 211);
    p.scale(scale, scale);
    auto rect = [&](double x, double y, double w, double h, double r, QColor fill) {
        p.setPen(Qt::NoPen);
        p.setBrush(fill);
        p.drawRoundedRect(QRectF(x, y, w, h), r, r);
    };
    rect(-252, -142, 504, 308, 18, "#181511");
    rect(-253, -155, 506, 308, 18, "#716b61");
    rect(-252, -154, 504, 306, 18, "#292723");
    rect(-246, -148, 492, 294, 14, "#191916");
    for (int i = -140; i < 143; i += 4) p.fillRect(QRectF(-240, i, 480, 1), QColor("#14ffffff"));
    rect(-225, -133, 450, 222, 12, "#101110");
    rect(-222, -130, 444, 215, 10, "#e6dbbd");
    const QColor stripes[] = {"#edaf44", "#d8582e", "#a03429", "#306366"};
    for (int i = 0; i < 4; ++i) p.fillRect(QRectF(-222, 6 + i * 19, 444, 19), stripes[i]);
    rect(-208, -116, 38, 38, 4, "#212422");
    QFont font;
    font.setBold(true);
    font.setPixelSize(26);
    p.setFont(font);
    p.setPen(QColor("#e9ddbf"));
    p.drawText(QRectF(-208, -116, 38, 38), Qt::AlignCenter, "A");
    p.setPen(QColor("#212422"));
    p.drawText(QPointF(153, -89), "C60");
    p.fillRect(QRectF(-152, -83, 288, 1.5), QColor("#99534c3c"));
    font.setFamily("Georgia");
    font.setItalic(true);
    p.setFont(font);
    p.drawText(QPointF(-150, -91), p.fontMetrics().elidedText(title, Qt::ElideRight, 281));
    rect(-166, -63, 332, 118, 55, "#fff3cf");
    rect(-164, -61, 328, 114, 53, "#141516");
    rect(-160, -56, 320, 104, 50, "#272a28");
    rect(-69, -33, 138, 57, 5, "#120f0d");
    p.save();
    p.setClipRect(QRectF(-67, -31, 134, 53));
    p.fillRect(QRectF(-67, -31, 134, 53), QColor("#a6aea4"));
    for (int side : {-1, 1})
        circle(p, side * 105, -5, 48 + 43 * std::sqrt(side < 0 ? 1 - progress : progress), QColor("#3c2518"));
    p.restore();
    for (int i = -5; i <= 5; ++i)
        p.fillRect(QRectF(i * 11.5 - 1, -32, 1.5, i % 5 ? 6 : 11), QColor("#ebddbb"));
    for (int side : {-1, 1}) {
        p.save();
        p.translate(side * 106, -4);
        circle(p, 0, 0, 45, QColor("#080807"));
        circle(p, 0, 0, 39, QColor("#545550"));
        circle(p, 0, 0, 36, QColor("#111313"));
        p.rotate(std::fmod(time * 180, 360.));
        circle(p, 0, 0, 30, QColor("#d1ccbb"));
        circle(p, 0, 0, 23, QColor("#0f0e0d"));
        for (int i = 0; i < 6; ++i) {
            p.rotate(60);
            rect(-3, 15, 6, 9, 1, "#dfdccb");
            circle(p, 0, 33, 2, QColor("#807e70"));
        }
        p.restore();
        for (int y : {-134, 132}) {
            p.save();
            p.translate(side * 234, y);
            circle(p, 0, 0, 7, QColor("#100e0b"));
            circle(p, 0, 0, 5, QColor("#91897c"));
            p.rotate(33 * side);
            rect(-4, -1, 8, 2, 0, "#28251f");
            rect(-1, -4, 2, 8, 0, "#28251f");
            p.restore();
        }
    }
    p.setPen(QColor("#141410"));
    p.setBrush(QColor("#282622"));
    p.drawPolygon(QPolygonF{{-178,150}, {-160,99}, {160,99}, {178,150}});
    for (int side : {-1, 1}) for (int x : {103, 137}) {
        circle(p, side * x, 128, x == 103 ? 6 : 10, QColor("#0b0b0a"));
        circle(p, side * x, 129, x == 103 ? 4 : 7, QColor("#37332b"));
    }
    rect(-80, 107, 160, 32, 4, "#12120e");
    for (int row = 0; row < 2; ++row) {
        double lit = (sound.level + (row ? sound.mid : sound.bass)) * 11;
        // Music already fills most of the meter, so a plain boost would hold it at full.
        // Widen the swing around 12 segments instead.
        lit *= gain > 1 ? std::pow(lit / 12, gain - 1) : gain;
        const int count = playing ? int(lit) : 0;
        for (int j = 0; j < 20; ++j)
            rect(-73 + j * 7.5, 115 + row * 10, 5.7, 6, 1,
                 j >= count ? "#39382e" : j < 13 ? "#9ddc94" : j < 17 ? "#ffbe43" : "#ff512c");
    }
}
}

void AudioVisualizer::paint(QPainter *painter) {
    if (height() < 1 || width() < 1) return;
    if (!tones || !tones->ramp()) {
        canvas = {};
        paintScene(*painter);
        return;
    }
    // Paint at the texture's resolution, then replace the finished scene's colors.
    const double ratio = painter->deviceTransform().m11();
    const QSize size(int(std::ceil(width() * ratio)), int(std::ceil(height() * ratio)));
    if (canvas.size() != size) canvas = QImage(size, QImage::Format_RGB32);
    canvas.setDevicePixelRatio(ratio);
    canvas.fill(Qt::black);
    {
        QPainter scene(&canvas);
        paintScene(scene);
    }
    AudioPalette::recolor(canvas, *tones->ramp());
    painter->drawImage(QPointF(), canvas);
}

void AudioVisualizer::paintScene(QPainter &p) {
    // A drawer can reduce the viewport to a sliver. Crop instead of generating
    // thousands of mountain segments for the last few pixels.
    const double scale = std::max(height() / 500, width() / 2400);
    const double sceneWidth = width() / scale;
    // Scale only what is drawn, so a change also shows while paused.
    const float gain = intensity == "gentle" ? .5f : intensity == "intense" ? 1.5f : 1;
    auto sound = spectrum;
    for (float *value : {&sound.bass, &sound.mid, &sound.level}) *value *= gain;
    for (float &band : sound.bands) band *= gain;
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.translate(width() / 2, height() / 2 - 250 * scale);
    p.scale(scale, scale);
    if (style == "orbit") orbit(p, sceneWidth, time, sound);
    else if (style == "mixtape") mixtape(p, sceneWidth, time, progress, title, spectrum, gain, !playback || running());
    else if (style == "jellyfish") jellyfish(p, sceneWidth, time, sound);
    else horizon(p, sceneWidth, time, sound);
    p.restore();
}
