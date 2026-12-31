// Questions to a drive that answers, and to one that doesn't.
#include "DriveQuestion.h"
#include "TestWait.h"
#include <QTemporaryDir>
#include <QThread>
#include <atomic>

#define CHECK(test) do { if (!(test)) { qCritical("Failure at %d: %s", __LINE__, #test); return 1; } } while (false)

namespace {
std::atomic_bool silent = false;
void waitForDrive() { while (silent) QThread::msleep(1); }

// How long the window's thread was busy with something.
template<typename Action>
qint64 taken(Action action) {
    QElapsedTimer clock;
    clock.start();
    action();
    return clock.elapsed();
}
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    // Long enough to tell waiting from not waiting on a busy computer too.
    DriveQuestion::patience = 1000;
    const auto quick = [] { return DriveQuestion::patience / 2; };
    {
        // A healthy drive answers before the window goes on, however many questions there are.
        DriveQuestion question;
        QList<int> answers;
        for (int i = 0; i < 100; ++i) question.ask([i] { return i; }, [&](int answer) { answers << answer; });
        CHECK(answers.size() == 100 && answers.last() == 99 && !question.waiting());
        // Nothing arrives twice.
        QCoreApplication::processEvents();
        CHECK(answers.size() == 100);
        // A question can lead to the next one, also for the same owner.
        bool second = false;
        question.ask([] { return 1; }, [&](int) { question.ask([] { return 2; }, [&](int answer) { second = answer == 2; }); });
        CHECK(second && !question.waiting());
        // Reading a folder never holds up the window.
        bool read = false;
        question.askLater([] { return true; }, [&](bool) { read = true; });
        QThread::msleep(50);
        CHECK(!read && question.waiting());
        CHECK(waitUntil([&] { return read; }, {}));
    }
    {
        // One action waits once, however many questions a silent drive gets.
        silent = true;
        const auto thread = QThread::currentThread();
        DriveQuestion first, second, third;
        QList<int> answers;
        const auto ask = [&](DriveQuestion &question, int number) {
            question.ask([number] { waitForDrive(); return number; }, [&answers, number, thread](int answer) {
                answers << (answer == number && QThread::currentThread() == thread ? number : -1);
            });
        };
        const auto waited = taken([&] { ask(first, 1); ask(second, 2); ask(third, 3); });
        CHECK(waited >= DriveQuestion::patience - 1 && waited < DriveQuestion::patience + quick());
        CHECK(answers.isEmpty() && first.waiting() && second.waiting() && third.waiting());
        // Later actions don't wait either until it has answered, not even for other files.
        QCoreApplication::processEvents();
        bool other = false;
        DriveQuestion healthy;
        CHECK(taken([&] { healthy.ask([] { return true; }, [&](bool) { other = true; }); }) < quick() && !other);
        CHECK(waitUntil([&] { return other; }, {}));
        // Another file takes the place of the old one, and nothing at all arrives for a question that was dropped.
        ask(first, 4);
        third.drop();
        CHECK(first.waiting() && !third.waiting());
        silent = false;
        CHECK(waitUntil([&] { return !first.waiting() && !second.waiting(); }, {}));
        for (int i = 0; i < 20; ++i) { QCoreApplication::processEvents(); QThread::msleep(5); }
        std::sort(answers.begin(), answers.end());
        CHECK((answers == QList<int>{2, 4}));
        // It has answered everything now, so the window waits for it again.
        bool answered = false;
        first.ask([] { QThread::msleep(20); return true; }, [&](bool) { answered = true; });
        CHECK(answered);
    }
    {
        // Many questions that a drive never answers leave room for others.
        silent = true;
        DriveQuestion::patience = 0;
        std::vector<std::unique_ptr<DriveQuestion>> stuck;
        for (int i = 0; i < 40; ++i) {
            stuck.push_back(std::make_unique<DriveQuestion>());
            stuck.back()->ask([] { waitForDrive(); return 0; }, [](int) { qFatal("Its owner is gone"); });
        }
        DriveQuestion healthy;
        bool answered = false;
        healthy.ask([](const DriveQuestion::Wanted &wanted) { return bool(wanted); }, [&](bool wanted) { answered = wanted; });
        CHECK(!answered && waitUntil([&] { return answered; }, {}));
        // Work that does more than look can tell that nobody waits for it any more.
        std::atomic_bool left = false;
        stuck.front()->ask([&](const DriveQuestion::Wanted &wanted) { waitForDrive(); left = !wanted; return 0; }, [](int) { qFatal("Its owner is gone"); });
        // The owners go before the drive answers.
        stuck.clear();
        silent = false;
        CHECK(waitUntil([&] { return bool(left); }, {}));
    }
    {
        // Several things to find out for one owner don't take each other's place, and go together.
        silent = true;
        QList<int> answers;
        DriveQuestions questions, dropped;
        for (int i = 1; i <= 3; ++i) questions.ask([i] { waitForDrive(); return i; }, [&](int answer) { answers << answer; });
        dropped.ask([] { waitForDrive(); return 0; }, [](int) { qFatal("It was dropped"); });
        CHECK(questions.waiting() && dropped.waiting() && answers.isEmpty());
        dropped.drop();
        // Someone else can bring an answer. It only counts while its owner still waits for that one.
        DriveQuestion question;
        int brought = 0;
        const auto old = question.expect([&](int answer) { brought = answer; });
        const auto last = question.expect([&](int answer) { brought = answer; });
        CHECK(question.waiting());
        old(1);
        CHECK(!brought && question.waiting());
        last(2);
        CHECK(brought == 2 && !question.waiting());
        last(3);
        CHECK(brought == 2);
        silent = false;
        CHECK(waitUntil([&] { return !questions.waiting(); }, {}));
        std::sort(answers.begin(), answers.end());
        CHECK((answers == QList<int>{1, 2, 3}) && !dropped.waiting());
    }
    {
        // A file dialog starts in the folder, or the nearest one that exists. On a silent drive it starts at home.
        DriveQuestion::patience = 1000;
        // Nobody waits while the drive still owes the dropped answer.
        CHECK(waitUntil([&] {
            bool answered = false;
            DriveQuestion question;
            question.ask([] { return true; }, [&](bool) { answered = true; });
            return answered;
        }, {}));
        QTemporaryDir directory;
        CHECK(directory.isValid() && DriveQuestion::startFolder(directory.path()) == directory.path());
        CHECK(DriveQuestion::startFolder(directory.filePath("Gone/Too")) == directory.path());
        DriveQuestion::asking = waitForDrive;
        silent = true;
        QCoreApplication::processEvents();
        CHECK(DriveQuestion::startFolder(directory.path()) == QDir::homePath());
        // Work that nobody waits for doesn't hold up the window.
        std::atomic_bool done = false;
        CHECK(taken([&] { DriveQuestion::hand([&] { done = true; }); }) < quick() && !done);
        silent = false;
        CHECK(waitUntil([&] { return bool(done); }, {}));
        DriveQuestion::asking = {};
    }
    {
        // The same file, written differently.
        CHECK(samePath("/Films/One.mkv", "/Films/Old/../One.mkv") && samePath("/Films/Caf\u00e9.mkv", "/Films/Cafe\u0301.mkv"));
        CHECK(!samePath("/Films/One.mkv", "/Films/Two.mkv") && !samePath("/Films/One.mkv", {}));
#ifdef Q_OS_WIN
        CHECK(samePath("C:\\Films\\One.mkv", "c:/films/one.mkv"));
#else
        CHECK(!samePath("/Films/One.mkv", "/films/one.mkv"));
#endif
    }
    return 0;
}
