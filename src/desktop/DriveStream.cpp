#include "DriveStream.h"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <map>
#include <system_error>
#include <tuple>
#include <vector>
#include <QDir>
#include <QFileInfo>
#include <mpv/client.h>
#include <mpv/stream_cb.h>
extern "C" {
#include <libavformat/avformat.h>
}
#ifdef Q_OS_WIN
#include <qt_windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef Q_OS_MACOS
#include <sys/mount.h>
#include <sys/param.h>
#else
#include <sys/vfs.h>
#endif
#endif

namespace {
using namespace std::chrono_literals;
constexpr char filePrefix[] = "drive://", folderPrefix[] = "folder://";

bool startsWith(const std::string &text, const char *prefix) { return text.compare(0, std::strlen(prefix), prefix) == 0; }

// Whether mpv takes a name for an address instead of a file.
bool isAddress(const std::string &name) {
    const auto end = name.find("://");
    return end != std::string::npos && end > 0 &&
        std::all_of(name.begin(), name.begin() + std::ptrdiff_t(end), [](unsigned char c) { return std::isalnum(c) || std::strchr("+-.", c); });
}

// A file on a drive, opened and read as mpv does it itself.
class DriveFile {
public:
    DriveFile() = default;
    DriveFile(const DriveFile &) = delete;
    DriveFile &operator=(const DriveFile &) = delete;
#ifdef Q_OS_WIN
    ~DriveFile() { if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle); }
    bool open(const std::string &path) {
        // Others can write to, rename and delete the file meanwhile.
        handle = CreateFileW(QDir::toNativeSeparators(QString::fromUtf8(path.c_str())).toStdWString().c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                             nullptr, OPEN_EXISTING, SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
        return handle != INVALID_HANDLE_VALUE && GetFileType(handle) == FILE_TYPE_DISK;
    }
    std::int64_t size() const {
        LARGE_INTEGER bytes;
        return GetFileSizeEx(handle, &bytes) ? bytes.QuadPart : -1;
    }
    std::int64_t read(char *data, std::size_t count, std::int64_t at) {
        OVERLAPPED place{};
        place.Offset = DWORD(at);
        place.OffsetHigh = DWORD(at >> 32);
        DWORD got = 0;
        return ReadFile(handle, data, DWORD(count), &got, &place) ? got : 0;
    }
    // Whether another computer has the file.
    bool remote() const {
        FILE_REMOTE_PROTOCOL_INFO info{};
        return GetFileInformationByHandleEx(handle, FileRemoteProtocolInfo, &info, sizeof info);
    }

private:
    HANDLE handle = INVALID_HANDLE_VALUE;
#else
    ~DriveFile() { if (fd >= 0) ::close(fd); }
    bool open(const std::string &path) {
        // mpv reads a pipe itself. Opening one here first would take it from mpv.
        struct stat info;
        if (stat(path.c_str(), &info) < 0 || !S_ISREG(info.st_mode)) return false;
        fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
        if (fd < 0) return false;
#ifdef Q_OS_MACOS
        // As in mpv, which reads ahead itself on a network drive.
        if (remote()) fcntl(fd, F_RDAHEAD, 0);
#endif
        return true;
    }
    std::int64_t size() const {
        struct stat info;
        return fstat(fd, &info) == 0 ? std::int64_t(info.st_size) : -1;
    }
    std::int64_t read(char *data, std::size_t count, std::int64_t at) { return pread(fd, data, count, off_t(at)); }
    // Whether mpv takes the drive for one on the network.
    bool remote() const {
        struct statfs drive;
        if (fstatfs(fd, &drive) < 0) return false;
#ifdef Q_OS_MACOS
        for (const char *type : {"afpfs", "nfs", "smbfs", "webdav", "osxfusefs", "fuse", "fusefs.sshfs", "macfuse"})
            if (std::strcmp(type, drive.f_fstypename) == 0) return true;
#else
        // AFS, AUFS, Ceph, CIFS, Coda, FhGFS, FUSE and its control files, GFS, GPFS, KAFS, Lustre, NCP, NFS, nfsd, PanFS, pipes, SMB,
        // StorNext, VMware's shared folders, OCFS2, SMB2, ACFS and IBRIX.
        for (const std::uint32_t type : {0x5346414Fu, 0x61756673u, 0x00C36400u, 0xFF534D42u, 0x73757245u, 0x19830326u, 0x65735546u, 0x65735543u,
                0x1161970u, 0x47504653u, 0x6B414653u, 0x0BD00BD0u, 0x564Cu, 0x6969u, 0x6E667364u, 0xAAD7AAEAu, 0x50495045u, 0x517Bu,
                0xBEEFDEADu, 0xBACBACBCu, 0x7461636Fu, 0xFE534D42u, 0x61636673u, 0x013111A8u})
            if (type == std::uint32_t(drive.f_type)) return true;
#endif
        return false;
    }

private:
    int fd = -1;
#endif
};

// The other Matroska files next to one, as a playlist. A file can say that parts of it are in others. mpv looks for those in
// the same folder, but only when it reads the file itself.
std::string neighbours(const std::string &path) {
    const QFileInfo file(QString::fromUtf8(path.c_str()));
    const auto name = file.fileName();
    std::vector<std::tuple<qsizetype, qint64, QString>> found;
    const auto entries = file.dir().entryInfoList({"*.mkv", "*.mka", "*.mks", "*.mk3d"}, QDir::Files | QDir::Hidden);
    for (const auto &entry : entries) {
        const auto other = entry.fileName();
        // A playlist has one name per line.
        if (other == name || other.contains('\n') || other.contains('\r')) continue;
        const auto same = std::mismatch(name.begin(), name.end(), other.begin(), other.end()).first - name.begin();
        found.emplace_back(-((same + 3) / 5), entry.size(), entry.filePath());
    }
    // In mpv's order, as it opens them until it has every part: similar names first, then small files.
    std::sort(found.begin(), found.end());
    std::string list = "#EXTM3U\n";
    for (const auto &[unlike, size, other] : found) list += filePrefix + other.toUtf8().toStdString() + '\n';
    return list;
}

std::atomic<int> abandoned{0};
}

// What mpv and the thread that asks the drive share about one file. The thread keeps it as long as it needs it.
struct DriveStream::Reader {
    enum Question { Nothing, Read, Size };

    Reader(std::string path, bool folder) : path(std::move(path)), folder(folder) {}
    const std::string path;
    const bool folder;

    std::mutex lock;
    std::condition_variable changed;
    Question question = Nothing;
    // mpv doesn't want an answer any more, mpv has let go of the file, and the thread is done with it.
    bool cancelled = false, closed = false, ended = false;
    bool leftBehind = false, remote = false;
    std::int64_t place = 0, answer = 0;
    std::size_t wanted = 0;
    // mpv frees its own memory when it stops waiting, but the drive can still write into this.
    std::unique_ptr<char[]> data;

    // For mpv's threads. Waits for the drive, or until mpv gives up on the file, which has no answer then.
    std::int64_t ask(Question what, std::unique_lock<std::mutex> &locked) {
        if (cancelled) return -1;
        question = what;
        changed.notify_all();
        changed.wait(locked, [this] { return question == Nothing || cancelled; });
        return question == Nothing ? answer : -1;
    }

    // The thread that asks the drive.
    void run() {
        DriveFile file;
        std::string list;
        if (const auto test = asking.load()) test(path);
        if (folder) list = neighbours(path);
        const bool works = folder || file.open(path);
        const bool onNetwork = works && !folder && file.remote();
        const auto firstSize = works && !folder ? file.size() : 0;
        bool growing = false;
        std::size_t room = 0;
        std::unique_lock locked(lock);
        remote = onNetwork;
        for (;;) {
            changed.wait(locked, [this] { return question != Nothing || closed; });
            if (closed) break;
            const auto what = question;
            const auto from = place;
            // Every system can read this much at once.
            const auto count = std::min<std::size_t>(wanted, 1 << 30);
            if (what == Read && count > room) {
                data.reset(new char[count]);
                room = count;
            }
            locked.unlock();
            std::int64_t result = -1;
            if (folder) {
                result = what == Size ? std::int64_t(list.size()) : std::int64_t(list.copy(data.get(), count, std::min<std::size_t>(from, list.size())));
            } else if (works) {
                if (const auto test = asking.load()) test(path);
                if (what == Size) result = file.size();
                // A file that has grown since it was opened, such as a download, may go on. Like mpv, wait up to 2 seconds for more.
                else for (int tries = 0; tries < 10; ++tries) {
                    result = std::max<std::int64_t>(0, file.read(data.get(), count, from));
                    if (result > 0) break;
                    growing = growing || file.size() > firstSize;
                    if (!growing) break;
                    locked.lock();
                    const bool stop = changed.wait_for(locked, 200ms, [this] { return cancelled || closed; });
                    locked.unlock();
                    if (stop) break;
                }
            }
            locked.lock();
            answer = result;
            question = Nothing;
            changed.notify_all();
        }
    }
};

namespace {
using Reader = DriveStream::Reader;

// mpv can still cancel a file that it has closed. So it gets a number, which can be out of date, instead of a pointer.
struct Readers {
    std::mutex lock;
    std::map<std::uintptr_t, std::shared_ptr<Reader>> all;
    std::uintptr_t last = 0;
};
// Never deleted, as mpv's threads can end after everything else.
Readers &readers() {
    static auto *const known = new Readers;
    return *known;
}
std::shared_ptr<Reader> known(void *number) {
    auto &[lock, all, last] = readers();
    const std::lock_guard locked(lock);
    const auto found = all.find(reinterpret_cast<std::uintptr_t>(number));
    return found == all.end() ? nullptr : found->second;
}

std::shared_ptr<Reader> open(const char *path, bool folder, mpv_stream_cb_info *info) {
    if (abandoned >= DriveStream::mostLeftBehind) return nullptr;
    const auto reader = std::make_shared<Reader>(path, folder);
    try {
        std::thread([reader] {
            reader->run();
            const std::lock_guard locked(reader->lock);
            reader->ended = true;
            if (reader->leftBehind) --abandoned;
            reader->changed.notify_all();
        }).detach();
    } catch (const std::system_error &) {
        return nullptr;
    }
    {
        auto &[lock, all, last] = readers();
        const std::lock_guard locked(lock);
        all.emplace(++last, reader);
        info->cookie = reinterpret_cast<void *>(last);
    }
    info->read_fn = [](void *number, char *data, std::uint64_t count) -> std::int64_t {
        const auto reader = known(number);
        if (!reader) return -1;
        std::unique_lock locked(reader->lock);
        reader->wanted = std::size_t(count);
        const auto got = reader->ask(Reader::Read, locked);
        if (got <= 0) return got;
        std::memcpy(data, reader->data.get(), std::size_t(got));
        reader->place += got;
        return got;
    };
    info->seek_fn = [](void *number, std::int64_t place) -> std::int64_t {
        const auto reader = known(number);
        if (!reader) return MPV_ERROR_GENERIC;
        const std::lock_guard locked(reader->lock);
        return reader->place = place;
    };
    info->size_fn = [](void *number) -> std::int64_t {
        const auto reader = known(number);
        if (!reader) return MPV_ERROR_UNSUPPORTED;
        std::unique_lock locked(reader->lock);
        const auto size = reader->ask(Reader::Size, locked);
        return size < 0 ? std::int64_t(MPV_ERROR_UNSUPPORTED) : size;
    };
    info->cancel_fn = [](void *number) {
        const auto reader = known(number);
        if (!reader) return;
        const std::lock_guard locked(reader->lock);
        reader->cancelled = true;
        reader->changed.notify_all();
    };
    info->close_fn = [](void *number) {
        const auto reader = known(number);
        if (!reader) return;
        {
            auto &[lock, all, last] = readers();
            const std::lock_guard locked(lock);
            all.erase(reinterpret_cast<std::uintptr_t>(number));
        }
        std::unique_lock locked(reader->lock);
        reader->closed = true;
        reader->changed.notify_all();
        // A drive that answers has closed the file by the time mpv says so, and can be ejected.
        if (reader->changed.wait_for(locked, 100ms, [&] { return reader->ended; })) return;
        reader->leftBehind = true;
        ++abandoned;
    };
    return reader;
}

// FFmpeg reads an MP4 file in huge pieces when its name looks like an address, which is slow on a slow drive. So these files get
// back the name they really have, from FFmpeg's own list of endings. The others keep theirs: with a real name, mpv would open what
// a cue sheet or a linked file names by itself.
bool needsRealName(const char *path) {
    static const auto *const mp4 = av_find_input_format("mp4");
    return mp4 && av_match_ext(path, mp4->extensions);
}
}

std::unique_ptr<DriveStream> DriveStream::attach(mpv_handle *mpv) {
    if (qEnvironmentVariableIsSet("PLAYER_QT_MPV_READS_FILES")) return nullptr;
    std::unique_ptr<DriveStream> stream(new DriveStream);
    const auto openFile = [](void *self, char *address, mpv_stream_cb_info *info) -> int {
        char *const path = address + std::strlen(filePrefix);
        auto reader = open(path, false, info);
        if (!reader) return MPV_ERROR_LOADING_FAILED;
        if (needsRealName(path)) std::memmove(address, path, std::strlen(path) + 1);
        auto &stream = *static_cast<DriveStream *>(self);
        const std::lock_guard locked(stream.lock);
        if (!stream.main) stream.main = std::move(reader);
        return 0;
    };
    const auto openFolder = [](void *, char *address, mpv_stream_cb_info *info) -> int {
        return open(address + std::strlen(folderPrefix), true, info) ? 0 : int(MPV_ERROR_LOADING_FAILED);
    };
    if (mpv_stream_cb_add_ro(mpv, "drive", stream.get(), openFile) < 0 || mpv_stream_cb_add_ro(mpv, "folder", nullptr, openFolder) < 0) return nullptr;
    auto *client = mpv_create_weak_client(mpv, "files");
    if (!client) return nullptr;
    // It only wants the hooks. Events nobody takes would fill its queue.
    for (int event = MPV_EVENT_START_FILE; event < MPV_EVENT_HOOK; ++event) mpv_request_event(client, mpv_event_id(event), 0);
    // Last, so a name that someone else gives the file counts.
    for (const char *hook : {"on_load", "on_load_fail", "on_preloaded"})
        if (mpv_hook_add(client, 0, hook, 100) < 0) { mpv_destroy(client); return nullptr; }
    stream->hooks = std::thread([self = stream.get(), client] { self->answerHooks(client); });
    return stream;
}

DriveStream::~DriveStream() {
    if (hooks.joinable()) hooks.join();
}

int DriveStream::leftBehind() { return abandoned; }

void DriveStream::answerHooks(mpv_handle *client) {
    for (;;) {
        const auto *event = mpv_wait_event(client, -1);
        if (event->event_id == MPV_EVENT_SHUTDOWN) break;
        if (event->event_id != MPV_EVENT_HOOK) continue;
        const auto &hook = *static_cast<mpv_event_hook *>(event->data);
        const std::string step = hook.name;
        if (step == "on_preloaded") {
            // mpv keeps more of a file in memory when its drive is on the network, but can't tell that here.
            std::shared_ptr<Reader> reader;
            {
                const std::lock_guard locked(lock);
                reader = std::move(main);
            }
            bool remote = false;
            if (reader) {
                const std::lock_guard locked(reader->lock);
                remote = reader->remote;
            }
            if (remote) mpv_set_property_string(client, "file-local-options/cache", "yes");
        } else {
            std::string name;
            if (char *current = mpv_get_property_string(client, "stream-open-filename")) {
                name = current;
                mpv_free(current);
            }
            {
                const std::lock_guard locked(lock);
                main.reset();
            }
            if (step == "on_load" && !name.empty() && !isAddress(name)) {
#ifdef Q_OS_WIN
                // In an address, mpv and FFmpeg only find the folder with these.
                std::replace(name.begin(), name.end(), '\\', '/');
#endif
                // mpv still knows the file by its real name, with this only for opening it.
                mpv_set_property_string(client, "stream-open-filename", (filePrefix + name).c_str());
                mpv_set_property_string(client, "file-local-options/ordered-chapters-files", (folderPrefix + name).c_str());
            } else if (step == "on_load_fail" && startsWith(name, filePrefix)) {
                // The way back: mpv tries it itself, and says what is wrong if that fails too.
                std::string address = "file://";
                for (const char c : name.substr(std::strlen(filePrefix))) address += c == '%' ? std::string("%25") : std::string(1, c);
                mpv_set_property_string(client, "stream-open-filename", address.c_str());
            }
        }
        mpv_hook_continue(client, hook.id);
    }
    mpv_destroy(client);
}
