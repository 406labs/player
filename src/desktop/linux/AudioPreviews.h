#pragma once

#include <QString>
#include <QThreadPool>
#include <QSet>
#include <atomic>

// Puts covers and waveforms in the desktop's shared thumbnail cache, where file managers look.
// GNOME runs thumbnailers in a sandbox that can't see an AppImage, so Player draws them itself.
class AudioPreviews final {
public:
    explicit AudioPreviews(QString cache);
    ~AudioPreviews();
    // Draws what the folder is missing, in the background and once per launch.
    void add(const QString &folder);
    void wait() { pool.waitForDone(); }
    static QByteArray uri(const QString &path);
private:
    void draw(const QString &path) const;
    const QString cache;
    QSet<QString> folders;
    std::atomic_bool stopped{false};
    QThreadPool pool;
};
