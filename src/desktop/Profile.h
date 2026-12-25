#pragma once

#include <QSettings>
#include <QStandardPaths>
#include <QString>
#include <QStringList>

// Where Player keeps its settings, history, data, caches and OpenSubtitles credentials.
// Player and Player Dev each have a profile of their own, so testing a build made from
// source never changes the history of the copy you watch with.
namespace Profile {
struct Identity {
    // Qt derives every settings file and data folder from these two names.
    QString organization, application;
    QSettings::Format format = QSettings::NativeFormat;
    // Names the OpenSubtitles credential in the system store.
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
bool isEmpty(const Identity &identity);

// Moves settings, data and caches from one profile into another that nothing has used yet,
// and rewrites saved paths that point into the old folders. Nothing stays behind. A folder
// that couldn't move is tried again on the next call. Returns false if any part failed.
bool move(const Identity &from, const Identity &to);
// Replaces the settings of one profile with a copy of another's. Data folders stay put.
bool copy(const Identity &from, const Identity &to);
// The profile Player Dev copies: the release build's, or the legacy one before it moves.
Identity source();

// Downloaded transcription and translation models. Player Dev uses the release build's,
// which saves downloading gigabytes twice.
QString models();

// The OpenSubtitles credential of this edition, and the ones to fall back on when it has
// none. Player moves a legacy credential into its own; Player Dev copies one.
QString credential();
QStringList credentialFallbacks();
bool movesCredentials();
}
