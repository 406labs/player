#pragma once
// The window's thread never asks a drive about a media file itself, since one that doesn't answer would freeze the
// window. It asks here instead, and goes on without the answer when that takes too long.
#include "PictureWait.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QList>
#include <QSemaphore>
#include <QThreadPool>
#include <functional>
#include <memory>
#include <optional>
#include <type_traits>
#include <utility>

// One thing to find out about files, for one owner. Asking again drops the question before, so a late answer
// about an old file never arrives. Only the window's thread asks.
class DriveQuestion {
public:
    // How long the window waits for answers, in milliseconds. A healthy drive needs far less, so what follows an answer
    // happens at once and in order. A later one arrives through the event loop. Tests set 0, which never waits.
    static inline int patience = 100;
    // Runs in the thread that is about to ask. Tests hold it up there, as a silent drive would.
    static inline std::function<void()> asking;

    DriveQuestion() = default;
    DriveQuestion(const DriveQuestion &) = delete;
    DriveQuestion &operator=(const DriveQuestion &) = delete;

    // Whether someone still waits for the answer, for work that does more than look.
    class Wanted {
    public:
        explicit operator bool() const { return !token.expired(); }
    private:
        friend class DriveQuestion;
        explicit Wanted(std::weak_ptr<char> token) : token(std::move(token)) {}
        std::weak_ptr<char> token;
    };

    // Work runs in another thread, so it may only use what it has a copy of, and can take a Wanted. Done gets its
    // result in this thread.
    template<typename Work, typename Done>
    void ask(Work work, Done done) { start(std::move(work), std::move(done), true); }
    // For more than a quick look, such as reading a folder. The answer always arrives through the event loop.
    template<typename Work, typename Done>
    void askLater(Work work, Done done) { start(std::move(work), std::move(done), false); }
    // For an answer that someone else brings: passes it on, unless something else was asked or this was dropped by then.
    template<typename Done>
    auto expect(Done done) {
        return [this, done = std::move(done), token = std::weak_ptr<char>(current = std::make_shared<char>())](auto &&...answer) {
            if (token.expired()) return;
            current.reset();
            done(std::forward<decltype(answer)>(answer)...);
        };
    }
    void drop() { current.reset(); }
    bool waiting() const { return bool(current); }

    // For work whose result nobody needs, such as deleting a folder.
    template<typename Work>
    static void hand(Work work) {
        threads().start([work = std::move(work)]() mutable {
            if (asking) asking();
            work();
        });
    }
    // Where a file dialog can start, because it looks there without asking anyone: in this folder, or the nearest one
    // that exists. A drive that doesn't answer has it start at home instead.
    static QString startFolder(const QString &folder) {
        QString start;
        DriveQuestion question;
        question.ask([folder] {
            for (QFileInfo nearest(folder);; nearest = QFileInfo(nearest.path())) {
                if (nearest.isDir()) return nearest.filePath();
                if (nearest.path() == nearest.filePath()) return QString();
            }
        }, [&start](const QString &found) { start = found; });
        return start.isEmpty() ? QDir::homePath() : start;
    }

private:
    template<typename Work, typename Done>
    void start(Work work, Done done, bool wait) {
        // Works for both kinds of work.
        auto run = [work = std::move(work)]([[maybe_unused]] const Wanted &wanted) mutable {
            if constexpr (std::is_invocable_v<Work &, const Wanted &>) return work(wanted);
            else return work();
        };
        struct Reply {
            std::optional<std::invoke_result_t<decltype(run) &, const Wanted &>> answer;
            QSemaphore ready;
            // Only for the window's thread: whether it stopped waiting, and whether it took the answer.
            bool late = false, taken = false;
        };
        const auto reply = std::make_shared<Reply>();
        // Once nobody waits for the answer any more, this question may be gone too.
        const auto deliver = [reply, receive = expect(std::move(done))] {
            if (std::exchange(reply->taken, true)) return;
            if (reply->late) --unanswered;
            receive(std::move(*reply->answer));
        };
        threads().start([reply, run = std::move(run), deliver, wanted = Wanted(current), app = QCoreApplication::instance()]() mutable {
            if (asking) asking();
            reply->answer.emplace(run(wanted));
            reply->ready.release();
            QMetaObject::invokeMethod(app, std::move(deliver), Qt::QueuedConnection);
        });
        if (!wait) return;
        if (answered(reply->ready)) { deliver(); return; }
        reply->late = true;
        ++unanswered;
    }
    // One action waits that long in all, however many questions it asks. And while a drive still owes an answer,
    // nobody waits for the next one.
    static bool answered(QSemaphore &ready) {
        const qint64 left = patience - waited / 1000000;
        if (unanswered || left <= 0) return false;
        if (!waited) QMetaObject::invokeMethod(QCoreApplication::instance(), [] { waited = 0; }, Qt::QueuedConnection);
        QElapsedTimer clock;
        clock.start();
        // Some of the work asks mpv, such as loading a subtitle file.
        const bool done = PictureWait::during([&] { return ready.tryAcquire(1, int(left)); });
        waited += qMax<qint64>(1, clock.nsecsElapsed());
        return done;
    }
    // Drives that don't answer keep these threads, and never one that something else needs.
    static QThreadPool &threads() {
        if (!pool) {
            pool = new QThreadPool;
            pool->setMaxThreadCount(64);
            // They answer through the app, so it waits for them, as it does for its own threads.
            qAddPostRoutine([] { delete std::exchange(pool, nullptr); });
        }
        return *pool;
    }
    static inline QThreadPool *pool = nullptr;
    // In nanoseconds, since the event loop last had a turn.
    static inline qint64 waited = 0;
    static inline int unanswered = 0;
    std::shared_ptr<char> current;
};

// Things to find out for one owner that don't take each other's place.
class DriveQuestions {
public:
    template<typename Work, typename Done>
    void ask(Work work, Done done) {
        const auto question = std::make_shared<DriveQuestion>();
        open.append(question);
        question->ask(std::move(work), [this, asked = std::weak_ptr(question), done = std::move(done)](auto &&answer) {
            open.removeOne(asked.lock());
            done(std::forward<decltype(answer)>(answer));
        });
    }
    void drop() { open.clear(); }
    bool waiting() const { return !open.isEmpty(); }

private:
    QList<std::shared_ptr<DriveQuestion>> open;
};

// Whether two names mean the same file. Goes by the names alone, so it doesn't ask the drive.
inline bool samePath(const QString &a, const QString &b) {
    // mpv, Qt and people can write the same name differently.
    const auto plain = [](const QString &path) {
        return QDir::cleanPath(QDir::fromNativeSeparators(path)).normalized(QString::NormalizationForm_C);
    };
#ifdef Q_OS_WIN
    return plain(a).compare(plain(b), Qt::CaseInsensitive) == 0;
#else
    return plain(a) == plain(b);
#endif
}
