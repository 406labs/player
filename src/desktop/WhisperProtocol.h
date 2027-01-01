#pragma once
#include <QCoreApplication>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>

namespace WhisperProtocol {
inline QString executable(const QString &name = QStringLiteral("player-whisper")) {
    QDir dir(QCoreApplication::applicationDirPath());
#ifdef Q_OS_MACOS
    if (dir.dirName() == "MacOS" && dir.cdUp() && dir.dirName() == "Contents")
        return dir.filePath("Helpers/" + name);
#endif
#ifdef Q_OS_WIN
    return dir.filePath(name + ".exe");
#else
    return dir.filePath(name);
#endif
}

// What the helpers report when the graphics processor does the work.
#ifdef Q_OS_MACOS
inline constexpr char gpu[] = "metal";
#else
inline constexpr char gpu[] = "vulkan";
#endif

// Only status crosses the pipe. Audio and subtitles stay in the private job directory.
struct Reader {
    QByteArray pending;
    QString error, language, family, backend;
    // The other languages with a fair share of the dialogue, the most first.
    QStringList others;
    // The language of the part that's being transcribed.
    QString part;
    QByteArray digest;
    int pass = 0, percent = 0, checking = -1, parts = -1, speakers = -1;
    bool ended = false, warning = false;
    // The helper couldn't use the GPU and went on with the processor.
    bool fallback = false;
    bool finished() const { return ended && pending.isEmpty(); }
    double progress(bool enhanced) const {
        if (!pass) return -1;
        return enhanced ? ((pass - 1) * 100 + percent) / 200.0 : percent / 100.0;
    }

    bool feed(const QByteArray &bytes) {
        pending += bytes;
        for (;;) {
            const auto newline = pending.indexOf('\n');
            if (newline < 0) return pending.size() <= 4096 && (!ended || pending.isEmpty());
            if (ended || newline > 4096) return false;
            const auto message = QJsonDocument::fromJson(pending.left(newline)).object();
            pending.remove(0, newline + 1);
            const auto type = message["event"].toString();
            if (type == "progress") {
                pass = message["pass"].toInt();
                percent = message["percent"].toInt(-1);
                if (pass < 1 || pass > 2 || percent < 0 || percent > 100) return false;
            } else if (type == "checking") {
                checking = message["percent"].toInt(-1);
                if (!pass || checking < 0 || checking > 100) return false;
            } else if (type == "part") {
                part = message["language"].toString();
                parts = message["percent"].toInt(-1);
                if (!pass || part.isEmpty() || parts < 0 || parts > 100) return false;
            } else if (type == "speakers") {
                speakers = message["percent"].toInt(-1);
                if (!pass || speakers < 0 || speakers > 100) return false;
            } else if (type == "ready") {
                family = message["family"].toString();
                backend = message["backend"].toString();
                fallback = message["fallback"].toBool();
                if (family.isEmpty() || (backend != "cpu" && backend != gpu)) return false;
            } else if (type == "error") {
                error = message["reason"].toString();
                language = message["likely"].toString();
                if (error.isEmpty()) return false;
                ended = true;
            } else if (type == "done") {
                language = message["language"].toString();
                others = message["others"].toVariant().toStringList();
                digest = message["digest"].toString().toLatin1();
                warning = message["warning"].toBool();
                ended = true;
            } else return false;
        }
    }
};
}
