#pragma once
// Puts finished work in its place. Windows doesn't let anyone rename, replace or delete a file that another program
// has open, and virus scanners and the Windows search often open a new file for a moment.
#include <QFile>
#include <QTemporaryFile>
#include <functional>

namespace FinishedFiles {
enum class Outcome {
    Done,
    // Something else has that name.
    Taken,
    // Another program has it open, so trying again can help.
    Held,
    Failed,
};

// A new file that Player writes itself. On Windows no other program can open it before it has its name, so there's
// never anything to wait for. It's deleted unless it gets one.
#ifdef Q_OS_WIN
class NewFile final : public QFile {
#else
class NewFile final : public QTemporaryFile {
#endif
public:
    explicit NewFile(const QString &folder);
    ~NewFile() override;
    bool create();
    // Gives it its name, in the same folder or another one on that disk. Never replaces anything, and can be tried
    // again with another name.
    Outcome place(const QString &path);
#ifdef Q_OS_WIN
private:
    const QString made;
#endif
};

// One try each.
Outcome renameFolder(const QString &from, const QString &to);
Outcome remove(const QString &path);
// Writes a whole file in one step, in place of an older one.
Outcome replace(const QString &path, const QByteArray &data);

// Tries a change again while another program has the file open, for as long as it's wanted. Still Held means that time
// is up. This waits in the thread that calls it, so never call it in the window's.
Outcome persist(const std::function<Outcome()> &change, const std::function<bool()> &wanted = {});
// How long that can take, in milliseconds.
inline int patience = 10000;
}
