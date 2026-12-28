#pragma once

#include <QSettings>
#include <QStandardPaths>
#include <QString>
#include <QStringList>

// Where Player keeps its settings, history, data, caches and credentials.
// Player and Player Dev each have a profile of their own, so testing a build made from
// source never changes the history of the copy you watch with.
namespace Profile {
struct Identity {
    // Qt derives every settings file and data folder from these two names.
    QString organization, application;
    QSettings::Format format = QSettings::NativeFormat;
    // Names the subtitle credentials in the system store.
    QString credential;
};

// Player and Player Dev.
Identity release();
Identity dev();
// The profile every earlier build used, named after the Qt prototype. Player moves it
// into its own profile, and Player Dev copies it while the release build hasn't moved it yet.
Identity legacy();

// Names the application after its edition and chooses its settings format. Call it before
// anything reads settings or a standard location.
void apply(const Identity &identity);
// The edition passed to apply(), the release build until then.
const Identity &current();
bool isDev();

QSettings *open(const Identity &identity);
QString location(const Identity &identity, QStandardPaths::StandardLocation type);
// True when a profile holds no settings. Values the Windows installer writes and the
// profile's own bookkeeping don't count.
bool isEmpty(const Identity &identity);

enum class Moved {
    Done,
    // The settings moved, but a folder didn't yet. The next call tries it again.
    Pending,
    // Nothing usable moved. The caller must not write settings before trying again or settle().
    Failed,
};
// Moves settings, data and caches into a profile that hasn't settled yet, rewrites saved
// paths that point into the old folders and removes what's left. Once a profile has
// settled, a legacy profile that appears later, from an older Player, stays where it is.
Moved move(const Identity &from, const Identity &to);
// Lets a profile start without moving the legacy one, which stays where it is.
bool settle(const Identity &identity);

// Replaces one profile's settings and folders with a copy of another's, rewriting saved
// paths into its own folders. Large files such as models are hard links where the disk
// allows, so they take no extra space.
bool copy(const Identity &from, const Identity &to);
// True until Player Dev has its first copy, or settings of its own.
bool wantsCopy(const Identity &identity);
// The profile Player Dev copies: the release build's, or the legacy one before it moves.
Identity source();

// Downloaded transcription and translation models of this edition.
QString models();

// Where Player notes the temporary folders of its jobs (JobFolder.h). All editions share it. It's
// outside the profiles because Player Dev copies Player's, and the copy of a note isn't locked.
QString jobNotes();

// The name of this edition’s credentials, and the names of the editions before it. Player
// clears an earlier one’s credentials; Player Dev leaves the release build’s alone.
QString credential();
QStringList credentialFallbacks();
bool movesCredentials();
}
