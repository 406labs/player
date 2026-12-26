#pragma once
#include "MediaProcess.h"

#include <QColor>
#include <QImage>
#include <QObject>
#include <array>
#include <optional>

// Replaces a visualizer scene's colors while keeping its light and dark structure.
class AudioPalette : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString source READ source WRITE setSource NOTIFY changed)
    Q_PROPERTY(QString cover READ cover WRITE setCover NOTIFY changed)
    Q_PROPERTY(QColor background READ background WRITE setBackground NOTIFY changed)
    Q_PROPERTY(QColor accent READ accent WRITE setAccent NOTIFY changed)
    Q_PROPERTY(QString active READ active NOTIFY changed)
public:
    // One replacement for each brightness, from the darkest tone to the lightest.
    using Ramp = std::array<QRgb, 256>;

    ~AudioPalette() override;
    static Ramp fromTheme(const QColor &background, const QColor &accent);
    static std::optional<Ramp> fromArtwork(const QImage &image);
    static void recolor(QImage &scene, const Ramp &ramp);

    QString source() const { return choice; }
    void setSource(const QString &value);
    // The media file with the embedded picture, or empty when the track has none.
    QString cover() const { return file; }
    void setCover(const QString &value);
    QColor background() const { return base; }
    void setBackground(const QColor &value);
    QColor accent() const { return tint; }
    void setAccent(const QColor &value);
    // The palette in use. Artwork falls back to the original colors.
    QString active() const;
    const std::optional<Ramp> &ramp() const { return colors; }
signals:
    void changed();
private:
    void refresh();

    QString choice = "original", file, loadedFile;
    QColor base, tint;
    std::optional<Ramp> artwork, colors;
    MediaProcess *decoder = nullptr;
};
