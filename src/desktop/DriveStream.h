#pragma once
// Reads local files for mpv. mpv can't stop a read of its own, so once a drive stops answering, it would keep the
// file and show no picture of the next one before the drive answers. Here every file has a thread of its own, which
// mpv can leave behind.
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

struct mpv_handle;

class DriveStream {
public:
    // For one mpv, right after mpv_initialize. It has to outlive that mpv. With PLAYER_QT_MPV_READS_FILES set, or when
    // this doesn't work, there is none, and mpv reads files itself.
    static std::unique_ptr<DriveStream> attach(mpv_handle *mpv);
    ~DriveStream();
    DriveStream(const DriveStream &) = delete;
    DriveStream &operator=(const DriveStream &) = delete;

    // Threads that still wait for a drive after mpv has let go of their files. With this many, mpv reads the next files
    // itself, so there are never more.
    static constexpr int mostLeftBehind = 16;
    static int leftBehind();

    // Runs in the thread that is about to ask a drive about this file. Tests hold it up there, as a silent drive would.
    static inline std::atomic<void (*)(const std::string &path)> asking{nullptr};

    struct Reader;

private:
    DriveStream() = default;
    void answerHooks(mpv_handle *client);
    // The file mpv opened first since it started to open one.
    std::mutex lock;
    std::shared_ptr<Reader> main;
    std::thread hooks;
};
