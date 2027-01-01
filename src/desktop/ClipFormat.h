#pragma once

#include <QDir>
#include <QStringList>
#include <QTemporaryDir>
#include <functional>

struct ClipRange {
    double duration = 0, start = 0, end = 0;
    bool valid() const;
    void adjust(bool trailing, double time, double step);
    void moveTo(double time);
    static QString timestamp(double time);
};

struct ClipFormat {
    enum Mode { Joined, Video, Audio, Separate };

    ClipRange range;
    QString source, externalAudio, subtitle, name;
    int videoStream = -1, audioStream = -1, subtitleStream = -1;
    QString audioCodec;
    bool copySrt = false;
    // ASS and SSA tracks keep their styles in an ASS sidecar. Other text becomes SRT.
    bool styled = false;
    Mode mode = Joined;
    double scanEnd = 0;
    // MPEG-TS and MPEG-PS files don't list their keyframes, so FFmpeg's seek can land after the one
    // the picture needs. Reading then starts lead seconds before the clip, and FFmpeg drops the rest.
    bool indexed = true;
    double lead = 0;
    // Encodes sound at a steady quality instead of a fixed bitrate. FFmpeg 9.1's AAC encoder can retry a
    // sound that starts after silence forever when it has a bitrate to keep. Older ones exceed AAC's
    // frame size without a bitrate.
    bool steadyQuality = false;
    // For when FFmpeg doesn't say. Player comes with 9.1 on macOS and Windows, and Linux may have an older one.
#ifdef Q_OS_LINUX
    static constexpr bool steadyByDefault = false;
#else
    static constexpr bool steadyByDefault = true;
#endif

    static bool supportsText(const QString &codec);
    // FFmpeg turns ASS styles into <font> tags sized for the original video, which an SRT
    // reader scales far too large. Keep the text, emphasis and position overrides.
    static QByteArray withoutFonts(const QByteArray &srt);
    QList<Mode> modes() const;
    QString validate() const;
    // The same for its files, which waits for their drive.
    QString missing() const;
    QStringList outputs() const;
    // Moves lead further back. Returns whether FFmpeg has to check that a keyframe follows it.
    bool extendLead();
    // Prints a packet when there is a keyframe between lead and the start of the clip.
    QStringList keyframeCheck() const;
    static bool foundKeyframe(const QByteArray &output);
    // Lists the AAC encoder's options, which show whether it needs steadyQuality.
    static QStringList encoderCheck();
    static bool needsSteadyQuality(const QByteArray &output);
    // Whether the encoder check printed its whole answer. FFmpeg on Windows sometimes prints it
    // all and then never ends (#405), so the answer counts even when FFmpeg has to be stopped.
    static bool answeredEncoderCheck(const QByteArray &output);
    // The FFmpeg runs that make the clip, in order. The sound comes first.
    QList<QStringList> exports(const QDir &stage) const;
    // Publish the whole directory only after all output files have been verified. This can wait for other programs, for
    // as long as the clip is wanted. If they keep the folder, it publishes a copy.
    QString publish(QTemporaryDir &stage, const std::function<bool()> &wanted = {}, bool copied = false) const;
};
