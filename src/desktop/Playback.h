#pragma once
#include "AudioDecoder.h"
#include "AudioEqualizer.h"
#include "DelayedSettings.h"
#include "DriveQuestion.h"
#include "DriveStream.h"
#include "HeldRequests.h"
#include "Loudness.h"
#include "MediaFile.h"
#include "PlaybackStore.h"
#include "Navigation.h"
#include "SleepTimer.h"
#include "ABLoop.h"
#include "MediaProcess.h"
#include <QObject>
#include <QQuickImageProvider>
#include <QMutex>
#include <QCache>
#include <QHash>
#include <QSet>
#include <QElapsedTimer>
#include <QTemporaryDir>
#include <QTimer>
#include <QVariant>
#include <QUrl>
#include <mpv/client.h>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

class History;
class TVmaze;

class PreviewImages : public QQuickImageProvider {
public:
    PreviewImages() : QQuickImageProvider(Image) {}
    void set(QImage image);
    QImage requestImage(const QString &, QSize *size, const QSize &) override;
private:
    QMutex mutex;
    QImage current;
};

class Playback : public QObject {
    friend class Navigation;
    friend class ABLoop;
    friend class Segments;
    friend class AudioWaveform;
    friend class SubtitleSync;
    friend class SecondSubtitles;
    friend class ClipExport;
    Q_OBJECT
    Q_PROPERTY(QString title MEMBER title NOTIFY changed)
    Q_PROPERTY(QString audioTitle MEMBER audioTitle NOTIFY changed)
    Q_PROPERTY(QString audioArtist MEMBER audioArtist NOTIFY changed)
    Q_PROPERTY(QString audioCover MEMBER audioCover NOTIFY tracksChanged)
    Q_PROPERTY(QString path READ path NOTIFY tracksChanged)
    Q_PROPERTY(bool loaded MEMBER loaded NOTIFY changed)
    Q_PROPERTY(bool hasVideo MEMBER hasVideo NOTIFY tracksChanged)
    Q_PROPERTY(bool audioOnly READ audioOnly NOTIFY tracksChanged)
    Q_PROPERTY(double videoAspect MEMBER videoAspect NOTIFY changed)
    // While a panel is open, text goes by the height of the picture times this, and not by the window's. 0 without one.
    Q_PROPERTY(double textScale READ textScale WRITE setTextScale)
    Q_PROPERTY(QStringList aspectRatios MEMBER aspectRatios CONSTANT)
    Q_PROPERTY(int aspectIndex MEMBER aspectIndex NOTIFY changed)
    Q_PROPERTY(QString nextFile MEMBER nextFile NOTIFY completionChanged)
    Q_PROPERTY(QString continuation MEMBER continuation NOTIFY continuationChanged)
    Q_PROPERTY(bool keyContinues MEMBER keyContinues NOTIFY continuationChanged)
    Q_PROPERTY(QString videoPolicy READ videoPolicy WRITE setVideoPolicy NOTIFY policyChanged)
    Q_PROPERTY(QString audioPolicy READ audioPolicy WRITE setAudioPolicy NOTIFY policyChanged)
    Q_PROPERTY(QString error MEMBER error NOTIFY changed)
    Q_PROPERTY(QString outputNotice READ outputNotice NOTIFY outputNoticeChanged)
    Q_PROPERTY(bool draggedOpens MEMBER draggedOpens NOTIFY draggedOpensChanged)
    // The file being opened, once that has taken a second. A drive that answers is faster.
    Q_PROPERTY(QString openingName MEMBER openingName NOTIFY openingNameChanged)
    Q_PROPERTY(double position MEMBER position NOTIFY changed)
    Q_PROPERTY(double duration MEMBER duration NOTIFY changed)
    Q_PROPERTY(bool paused MEMBER paused NOTIFY changed)
    Q_PROPERTY(bool subtitles MEMBER subtitles NOTIFY changed)
    Q_PROPERTY(QString preview MEMBER preview NOTIFY previewChanged)
    Q_PROPERTY(bool previewApproximate MEMBER previewApproximate NOTIFY previewChanged)
    Q_PROPERTY(qint64 previewUsec MEMBER previewUsec NOTIFY previewChanged)
    Q_PROPERTY(QStringList episodes MEMBER episodes NOTIFY folderChanged)
    Q_PROPERTY(int episode MEMBER episode NOTIFY folderChanged)
    Q_PROPERTY(QVariantList audioTracks MEMBER audioTracks NOTIFY tracksChanged)
    Q_PROPERTY(QVariantList subtitleTracks MEMBER subtitleTracks NOTIFY tracksChanged)
    // The subtitle track also shown at the top, or 0.
    Q_PROPERTY(int secondSubtitleId READ secondSubtitleId NOTIFY tracksChanged)
    Q_PROPERTY(int volume READ volume WRITE setVolume NOTIFY volumeChanged)
    Q_PROPERTY(double speed READ speed WRITE setSpeed NOTIFY speedChanged)
    // While looking something up: the file and position to go back to, or empty.
    Q_PROPERTY(QVariantMap lookedFrom READ lookedFrom NOTIFY lookUpChanged)
    Q_PROPERTY(QString speedText READ speedText NOTIFY speedChanged)
    Q_PROPERTY(double audioDelay MEMBER audioDelay NOTIFY changed)
    Q_PROPERTY(double subtitleDelay MEMBER subtitleDelay NOTIFY changed)
public:
    // The second subtitle's requests carry this in the low byte and the open file's number above it, like seeks.
    // Its decisions wait until mpv has answered all of the open file's requests.
    static constexpr uint64_t secondReply = 19;
    Playback(PreviewImages *images, History &history, bool headless);
    History &history;
    void attachTVmaze(TVmaze &service);
    Q_PROPERTY(bool hasPrevious READ hasPrevious NOTIFY folderChanged)
    Q_PROPERTY(bool hasNext READ hasNext NOTIFY folderChanged)
    bool hasPrevious() const { return previousIndex >= 0; }
    bool hasNext() const { return nextIndex >= 0; }
    bool audioOnly() const { return !hasVideo && !audioTracks.isEmpty(); }
    Navigation navigation{*this};
    SleepTimer sleep;
    ABLoop abLoop{*this};
    Loudness loudness{[this](double dB, bool rewrite) { return applyLoudness(dB, rewrite); }};
    const QString &mediaPath() const { return file; }
    // The file's own timestamp at position 0.
    double startTime() const { return demuxerStart; }
    // Of the picture, or 0 if it isn't known.
    double frameRate() const { return framesPerSecond; }
    SubtitleTiming timing() const { return record.subtitleTiming(subtitleKey); }
    QString videoPolicy() const { return videoCompletion; }
    QString audioPolicy() const { return audioCompletion; }
    void setVideoPolicy(const QString &value) { setPolicy(false, value); }
    void setAudioPolicy(const QString &value) { setPolicy(true, value); }
    bool hasVideo = false, loaded = false;
    double videoAspect = 0;
    const QStringList aspectRatios{tr("Default"), "16:9", "4:3", "16:10", "1.85:1", "2.35:1", "1:1"};
    int aspectIndex = 0;
    void setRememberAspect(bool enabled);
    Q_INVOKABLE void chooseAspect(int index);
    QString nextFile;
    // The video that the system's Play/Pause key opens from History. Empty while the key does nothing there.
    QString continuation;
    // The setting for that, which also shows the window when the key starts a video, and on macOS lets the key
    // open Player.
    bool keyContinues = false;
    ~Playback() override;
    // The player of the open file. Crossfade moves audio files between players.
    mpv_handle *handle() const { return active->client.get(); }
    // Videos, and everything about drawing them, stay in the first player.
    mpv_handle *videoHandle() const { return decks.front()->client.get(); }
    QList<mpv_handle *> handles() const;
    // The open file's player, then the previous track's while it fades out.
    QList<mpv_handle *> audibleHandles() const;
    void rendererReady(bool software);
    void fail(QString message);
    Q_INVOKABLE void open(const QString &path);
    Q_INVOKABLE void openAt(const QString &path, double seconds);
    // The file that's open, or History, stays until the drive has answered. Then opened runs, unless the file can't be
    // opened or another one was chosen meanwhile.
    void openAt(const QString &path, double seconds, const std::function<void()> &opened);
    // Runs before someone leaves the open file for another one or for History, with what leaves it. True when that has to
    // wait for an answer. Files that end or fail by themselves don't ask.
    std::function<bool(const std::function<void()> &leave)> askToLeave;
    // Whether a file was chosen whose drive hasn't answered yet.
    bool opening() const { return choosing.waiting(); }
    QString openingName;
    // The file is shorter than its saved place, so mpv's first picture comes from its end and not from where it opens.
    bool pictureHidden = false;
    // The screen keeps its picture while mpv draws text in another size for a screenshot.
    bool pictureHeld = false;
    double textScale() const { return panelTextScale; }
    void setTextScale(double scale);
    // Shows a place, such as a line that was found in another episode. History, the place saved for that file and
    // automatic skips stay out of it until the viewer keeps watching there.
    Q_INVOKABLE void lookUp(const QString &path, double seconds);
    // Returns to where the first look-up began.
    Q_INVOKABLE void goBack();
    // Keeps watching here instead.
    Q_INVOKABLE void stay();
    bool lookingUp() const { return lookUpFrom.has_value(); }
    QVariantMap lookedFrom() const;
    // Seconds of a file that someone who only looks something up wouldn't watch. Tests don't wait as long.
    double enoughToStay = 120;
    // Whether this file is opening, or has so little read ahead that nobody else should use the drive. It asks mpv for
    // the next call.
    bool starving();
    Q_INVOKABLE void showHistory();
    Q_INVOKABLE void reveal();
    // The time to mark or save. Right after a pause, position is still the last time mpv showed.
    Q_INVOKABLE double settledPosition();
    Q_INVOKABLE void saveScreenshot(const QString &folder, bool withSubtitles = false);
    Q_INVOKABLE void refreshEpisodes() { if (loaded) scanFolder(); }
    Q_INVOKABLE void respondToNext(bool playNext, bool remember);
    Q_INVOKABLE void dismissError() { fail({}); }
    // Says why there's no sound: it has nowhere to play, until an output returns, or mpv can't decode it.
    // Either can be dismissed.
    QString outputNotice() const;
    Q_INVOKABLE void dismissOutputNotice();
    // A jump close to the end that nobody waited for counts when the file is left, unless the file is known to end early.
    void save(bool leaving = false);
    Q_INVOKABLE void chooseFile();
    // The smoke test answers for the system's file dialog.
    std::function<QString()> mediaChooser;
    // Runs after a track change and between two requests that mpv has to take as one. Tests wait there, as a busy
    // computer can.
    static inline std::function<void()> betweenRequests;
    // Finds out whether dropping these opens media: one file that can be read, of a kind Player knows.
    Q_INVOKABLE void lookAtDragged(const QList<QUrl> &urls);
    bool draggedOpens = false;
    Q_INVOKABLE void openDroppedFile(const QUrl &url);
    Q_INVOKABLE void openEpisode(int index);
    Q_INVOKABLE void stepEpisode(int direction);
    Q_INVOKABLE void cycleTrack(bool audio);
    Q_INVOKABLE void chooseTrack(bool audio, int id);
    // Shows another subtitle track at the top as well, or none with 0. The main track can't be both.
    Q_INVOKABLE void chooseSecondTrack(int id);
    int secondSubtitleId() const;
    Q_INVOKABLE void setDelay(bool audio, double seconds);
    int volume() const { return level; }
    void setVolume(int value);
    static constexpr double minimumSpeed = .25, maximumSpeed = 4.;
    double speed() const { return speedSteps / 1000.; }
    QString speedText() const { return QString::number(speed(), 'f', 3) + QStringLiteral("×"); }
    void setSpeed(double value);
    Q_INVOKABLE void adjustSpeed(int steps, bool fine) { setSpeed(speed() + steps * (fine ? .1 : 1.)); }
    Q_INVOKABLE void toggleMute() { setVolume(level ? 0 : unmuted); }
    Q_INVOKABLE void chooseSubtitles();
    Q_INVOKABLE void addSubtitles(const QString &path) { addSubtitles(path, {}); }
    // Then says whether that worked. Nothing is said once another file opens.
    void addSubtitles(const QString &path, const std::function<void(bool)> &added);
    const PlaybackRecord &playbackRecord() const { return record; }
    void attachGenerated(const GeneratedSubtitle &track, bool select, const GeneratedSubtitle::Attached &done);
    // Whether this video is open, or opening.
    bool isOpen(const QString &video) const;
    // Adds new subtitles that are usable to the open video, without switching to them.
    bool keepGenerated(const GeneratedSubtitle &track);
    Q_INVOKABLE void toggleSubtitles();
    Q_INVOKABLE void togglePause();
    Q_INVOKABLE void seek(double seconds);
    Q_INVOKABLE void skip(double seconds);
    Q_INVOKABLE void beginScrub();
    Q_INVOKABLE void scrub(double seconds);
    Q_INVOKABLE void endScrub();
    // Pause on the current frame during a timing drag, then restore playback without seeking.
    Q_INVOKABLE void holdFrame();
    Q_INVOKABLE void releaseFrame();
    void setEqualizer(const AudioEqualizer::Sound &value);
    double playingGain() const { return active->equalizer->playingGain(); }
    // Whether every track that is heard has reached this sound.
    bool soundPlaying(const AudioEqualizer::Sound &value) const {
        return active->equalizer->playing() == value && (!outgoing || outgoing->equalizer->playing() == value);
    }
    void setEvenLoudness(bool enabled);
    // Seconds that consecutive audio tracks overlap. 0 plays them one after another.
    void setCrossfade(int seconds);
    Q_INVOKABLE void requestPreview(double seconds);
    Q_INVOKABLE void clearPreview();
    const QString &path() const { return file; }
    QString title, error, preview;
    bool previewApproximate = false;
    qint64 previewUsec = -1;
    QStringList episodes;
    // What Player would open next, such as the next episode, or empty.
    QString upcoming;
    int episode = -1;
    QVariantList audioTracks, subtitleTracks;
    double audioDelay = 0, subtitleDelay = 0;
    double position = 0, duration = 0;
    bool paused = false, subtitles = true;
signals:
    void rendererConfigured(bool software);
    void videoAspectChanged();
    void subtitleTimingChanged();
    // mpv's subtitle speed, which also applies to the second subtitle.
    void subtitleSpeedChanged();
    void subtitleChosen();
    // Another second subtitle, or none, was set. It counts at once, even while mpv has yet to answer earlier requests.
    void secondChosen();
    void subtitleLineChanged();
    void audioDelayEdited(double previous);
    void changed();
    void draggedOpensChanged();
    void openingNameChanged();
    void previewChanged();
    void frameRequested();
    void folderChanged();
    void upcomingChanged();
    void tracksChanged();
    void volumeChanged();
    void speedChanged();
    // Explicit actions and automatic power profile changes share the playback card.
    void indicatorRequested(QString symbol, QString text, double progress);
    void seekRequested(double target, bool forward);
    // A file has been chosen, which Player may still have to find.
    void openingStarted();
    // Next is the file that follows, or empty without one.
    void mediaChanging(const QString &next);
    void mediaReady();
    // The open file has the tracks and the choices that were saved with it.
    void tracksRestored();
    void progressSaved(const QString &path, int percent);
    void policyChanged();
    void completionChanged();
    void continuationChanged();
    void outputNoticeChanged();
    void restoreWindow();
    void lookUpChanged();
private:
    struct Deck {
        // Reads its files. It outlives the client.
        std::unique_ptr<DriveStream> files;
        // For requests that it has to take as one. It outlives the client too.
        std::unique_ptr<HeldRequests> requests;
        std::unique_ptr<mpv_handle, decltype(&mpv_terminate_destroy)> client{mpv_create(), mpv_terminate_destroy};
        // Reads the time for a mark. It has its own events, so waiting for one here leaves the client's alone.
        std::unique_ptr<mpv_handle, decltype(&mpv_destroy)> reader{nullptr, mpv_destroy};
        uint64_t reads = 0;
        std::unique_ptr<AudioEqualizer> equalizer;
        // Playlist entries identify events left over from an earlier file.
        qint64 requested = -1, started = -1;
        // Fade edits whose events are still to come.
        int edits = 0;
        // Who paused this player: nobody, Player with its last request, or mpv by itself, as at the end of a file. Only a
        // request to play starts it again.
        enum class Pause { None, Asked, Own } pause = Pause::Asked;
        bool paused() const { return pause != Pause::None; }
        // Requests that mpv has yet to answer.
        int pauses = 0;
        // To step, mpv plays until the next frame shows and then pauses. A seek makes it forget that pause, and a start
        // before it is undone by it. So the pause Player asked for goes ahead of either again.
        void repeatPause() const;
        bool ended = false;
        // Since when mpv's time stands still, and how much of the file played like that before its end. A picture that
        // stays on screen, as at the end of a screen recording or a slide show, has a single time.
        // mpv sets how long it stays when it appears, so a later change of speed makes no difference.
        QElapsedTimer still;
        double stillSpeed = 1, stood = 0;
        void showed(double speed) { still.start(); stillSpeed = speed; }
        // mpv found nothing to show or play after a seek and went on to the end by itself. Its time is then the length.
        bool wentOn = false;
        // No sound output opened, so mpv plays into its null output.
        bool outputLost = false;
        bool wantsNull = false;
        // The tracks this player had selected last.
        QByteArray selection;
        // Whether they have changed since its latest seek, or it has dropped its buffers for one that it hasn't begun yet.
        enum class Tracks { Settled, Switched, Dropped } tracks = Tracks::Settled;
        // mpv got the place to start from with the file, and hasn't settled there yet.
        bool startGiven = false;
    };
    // The next track, loaded and paused in a silent player.
    struct Next {
        Deck *deck;
        MediaFile file;
        double start = 0, duration = 0, length = 0;
        // What the fades were made for.
        double ending = 0;
        int setting = 0;
        bool linear = false;
        // Seconds kept free before the blend for the seek that cues this track.
        double margin = .6;
        // A cue is ready once the seek it sent has begun and playback restarted after it.
        bool loaded = false, cueing = false, sought = false, cued = false;
        // Whether the current track has its fade out.
        bool fading = false;
    };
    struct Tracks {
        QByteArray selection;
        QVariantList audio, subtitles;
        QString audioKey, subtitleKey, secondKey;
        bool video = false, cover = false, rendered = false, secondRendered = false;
        // mpv's ids of the second subtitle's retimed copies, by file.
        QHash<QString, int> copies;
        QString secondCopy;
    };
    // Null when mpv can't start another player.
    Deck *addDeck();
    // mpv's result: negative when the file can't be loaded.
    int loadInto(Deck &deck, const QString &path, const QByteArray &options, double start = 0, const QByteArray &audio = "auto");
    // The place someone asked for, or else the saved one. 0 is the beginning.
    double openingPlace() const { return requestedStart >= 0 ? requestedStart : record.resumePosition(); }
    void openingLanded();
    // Before 0.42, mpv closes a file without a picture when it can't decode the first audio
    // track. This opens it again with one it can, and gives up when there is none.
    void openAnotherTrack(int error);
    // Back to History, because of mpv's error.
    void giveUp(int error);
    void closeFile();
    void silence(Deck &deck);
    void handleOther(Deck &deck, const mpv_event &event);
    // A read that waits for mpv can block the window for hundreds of milliseconds while a file opens.
    void askForOutput(Deck &deck);
    void outputChanged(Deck &deck, const mpv_event &event);
    void reopenOutput(Deck &deck);
    void updateOutput();
    // Playback that would start before a seek does waits for it.
    int setPaused(bool value);
    int sendPaused(bool value);
    static bool filter(Deck &deck, const char *action, const QByteArray &value, bool wait = true);
    // Puts a fade at the end of the chain, after the equalizer and its limiter.
    static bool fadeLast(Deck &deck, const char *label, const QByteArray &value, bool wait = true);
    void prepareNext(const QString &path);
    void nextLoaded();
    void cueNext(double left);
    void uncueNext();
    void dropNext();
    bool blendHeld() const;
    void updateBlend();
    bool endKnown();
    bool endFound = false, estimatedLength = false;
    // Takes mpv's current length for a file that only has an estimate.
    void updateEstimate();
    // Plays from the start when the file has become shorter than the position it opened at.
    bool startOverShortened();
    void startBlend();
    void endBlend();
    void protectBlend(bool reorder);
    void useFirstDeck();
    // Asks its drive about a file, and goes on if it can be opened.
    void find(const QString &path, const std::function<void(const MediaFile &)> &found);
    void openFound(const MediaFile &found, double seconds, const std::function<void()> &opened);
    // For what someone does. Nothing asks about opening the same file again.
    void leave(const QString &next, const std::function<void()> &go);
    void beginFile(const MediaFile &found);
    // The file about to open, if any. A measurement of any other file stops.
    void resetMedia(const QString &opening = {});
    bool rememberAspect = false;
    bool applyAspect(int index);
    void fileLoaded(std::optional<double> blendStart = {});
    QString audioTitle, audioArtist, audioCover;
    void clearCompletion();
    void finishPlayback();
    // Saves the place, and goes on to what follows unless the file ended early.
    void endReached(bool early);
    // Looks, silently, whether the file has anything near its end. A whole one does, even if a jump there found nothing.
    void checkEnd(double target);
    void endChecked(bool whole);
    bool checkingEnd = false;
    void applyTiming(bool audio, const QString &key);
    void restoreTracks();
    void chooseTracks();
    int externalTrack(const QString &path) const;
    void stepFrame(bool back);
    // mpv seeks to the current frame when the decoder changes back. Its restart counts once mpv has
    // confirmed the change, since an earlier step can leave one behind.
    void restoreDecoder();
    enum class DecoderSeek { No, Requested, Started } decoderSeek = DecoderSeek::No;
    QTimer decoderTimeout;
    // Asks without waiting, since mpv can be waiting for a picture from this thread.
    void askForSeeking();
    void decoderSettled(const mpv_event &event);
    // Playback was asked to start before mpv began a seek, so it starts once mpv has.
    bool resumeAfterSeek = false;
    void resumeIfWaiting();
    // Starts playback anyway if mpv never says that the seek began.
    QTimer resumeTimeout;
    // Whether the viewer has playback paused.
    bool pausedNow() const;
    // Whether somebody paused it. A file finishes only while it's meant to play, and otherwise stays at its end.
    bool waitsForPlay() const;
    void waitAtEnd();
    bool atEnd() const;
    QByteArray savedDecoder;
    bool backstepAfterRestart = false;
    // False when mpv can't decode the audio track. The one that was playing then plays on.
    bool selectTrack(bool audio, int id);
    // mpv's result. Without an id, mpv plays none.
    int switchTrack(const char *property, int id);
    // Whether mpv has a video track or cover selected, which keeps a file open without sound.
    bool showsPicture() const;
    bool decoderStarts(int id) const;
    // What FFmpeg found in the files with sound, while mpv could close this one for want of a decoder.
    QHash<QString, QList<AudioStream>> streams;
    // Selects, remembers and announces the viewer's choice.
    bool pickTrack(bool audio, int id);
    void announceUndecodable(const QVariantMap &track);
    // Audio tracks of this file whose decoder didn't start.
    QSet<int> undecodable;
    // Set while none of this file's audio can be decoded.
    QString undecodableNotice;
    void refreshTracks();
    PlaybackStore store;
    PlaybackRecord record;
    QString videoCompletion, audioCompletion;
    // A sleep timer that counts files loads the next one whatever the setting says.
    QString completionPolicy() const {
        return sleep.overridesCompletion() ? QStringLiteral("always") : hasVideo ? videoCompletion : audioCompletion;
    }
    void setPolicy(bool audio, const QString &value);
    QString audioKey, subtitleKey, secondSubtitleKey;
    int renderedSubtitleId = -1;
    // Retimed copies of the second subtitle and their mpv ids, -1 until mpv lists them. They stay out of the track list,
    // and each stays here until mpv no longer lists it, when its file goes too.
    QHash<QString, int> secondCopies;
    // The copy mpv shows as the second subtitle, if any.
    QString secondCopyShown;
    // mpv's subtitle speed, which also applies to the second subtitle.
    double subtitleSpeed = 1;
    // The second subtitle's requests mpv has yet to answer. The track list is read again once it has answered them all.
    int secondRequests = 0;
    uint64_t secondFile = 0;
    // Sends one of the second subtitle's requests with `send(replyId)`, which returns mpv's result, and counts it only
    // if mpv accepts it. One mpv refuses at once, as with a full event queue, never gets an answer.
    template<typename Send> bool sendSecond(Send send) {
        if (send(secondReply | secondFile << 8) < 0) return false;
        ++secondRequests;
        return true;
    }
    // Reads the track list without waiting for mpv. Its answer counts only if no other read and no other file came
    // after it.
    void requestTracks();
    uint64_t trackReads = 0;
    bool setSecondTrack(int id);
    bool clipEditing = false;
    bool completed = false;
    void seekTo(double seconds, bool forward, bool feedback = true);
    // How far mpv is with the latest seek. Each one has a number, so an answer to an earlier one is ignored.
    // While a seek is underway, a call that waits for mpv can hold up this thread until mpv gives up on
    // the picture it wants drawn.
    enum class SeekState { Landed, Sent, Accepted, Started } seekState = SeekState::Landed;
    uint32_t seekNumber = 0;
    // Whether mpv may not have begun the latest seek yet.
    bool seekWaits() const;
    // A track change goes along with it.
    int sendSeek(double target, const std::function<void()> &change = {});
    void seekAnswered(const mpv_event &event);
    void askForPosition();
    void askIfEnded(Deck &deck);
    // An answer is to askForPosition(), and to the latest seek. Anything else is a report mpv sent by itself.
    void positionChanged(double seconds, bool answer = false);
    // The time playback has reached, or the last one known during a seek.
    double exactPosition();
    // Set from a pause until position has the time mpv stopped at.
    bool pausing = false;
    void observePosition(double seconds, bool answer);
    // What mpv gives as its time isn't always a place in the file. Until it has something to show or play after a seek,
    // that's the time it was sent to, and without anything there the file's length.
    bool played(double seconds) const;
    // mpv's time, unless a seek is underway or nothing was played there.
    std::optional<double> readTime();
    void reach(double seconds);
    // What mpv gets for a target. No picture or sound is a millionth of a second beside it, so it can't be mistaken for one.
    double seekTime(double target) const;
    double sentTo = -1;
    // The last place that was shown or heard, or negative without one. After a jump, position is only its target until
    // mpv has shown or played something from there.
    double reached = -1;
    bool unproven = false;
    // Whether playback goes on from wherever the jump ends up.
    bool playOn = false;
    // Where the file turned out to stop before its stated length, or negative.
    double cutAt = -1;
    // Nothing was found near its stated end.
    bool endMissing = false;
    // Negative without a place that is known.
    double placeToSave(bool leaving) const;
    bool seekInProgress() const { return scrubbing || seekTimeout.isActive(); }
    void cancelScrubAndSeek();
    void previewScrub();
    // What openingName waits for.
    QString awaited;
    int awaitedParts = 0;
    QTimer openingDelay;
    void awaitOpening(const QString &path);
    void finishOpening();
    void setOpeningName(const QString &name);
    QTimer seekTimeout, scrubTimer, landingTimer;
    QTimer texturesTimeout;
    double interpolationThreshold = .01;
    QElapsedTimer lastScrubSeek;
    double seekTarget = 0;
    // Set while the A–B loop seeks to where playback already is, which leaves a sleep fade as it was.
    bool keepingSleepFade = false;
    bool scrubbing = false, resumeAfterScrub = false, scrubForward = true;
    bool holding = false, resumeAfterHold = false;
    double requestedStart = -1;
    struct LookUp {
        // Without a file, it began in History.
        QString file;
        double position = 0;
        // How much of the file here has played.
        double watched = 0;
    };
    std::optional<LookUp> lookUpFrom;
    // Where a look-up goes back to that leaves the file. It can take a while until the other one opens.
    LookUp left;
    LookUp wayBack(bool leaving);
    void setLookUp(std::optional<LookUp> value);
    // Tells History that this file is the one that is watched.
    void enterHistory();
    bool lowCache = false;
    int previousIndex = -1, nextIndex = -1;
    TVmaze *ordering = nullptr;
    void updateOrder();
    void scanFolder(int direction = 0);
    // How many files autoplay would open after this one, and the first of them.
    int autoplayFollowing(QString *path) const;
    void updateFollowing();
    // The video to measure after this one: what autoplay loads or offers, or else what Next opens.
    void updateUpcoming();
    // The selected audio stream of the file itself. An external track has none.
    int loudnessStream(int trackId) const;
    // One step of a loudness ramp. False when the step has to wait.
    bool applyLoudness(double dB, bool rewrite);
    // A gain that applies at once, as for a new audio track.
    void setLoudness(double dB);
    bool setGain(double dB, bool rewrite);
    // Writes changes made in place into the filters, so mpv rebuilding them keeps them.
    void commitEqualizer();
    // Whether mpv's A-B loop is about to return to its start, and whether it is too short to wait for.
    bool nearLoopEnd() const;
    bool shortLoop() const;
    // The sleep timer's fade, on the open file and on a track still fading out under it.
    struct SleepFade {
        // A fade at the end of the last file, rather than one where a minute timer fired.
        bool final = false;
        double end = 0;
        QList<std::pair<Deck *, QByteArray>> filters;
    };
    std::optional<SleepFade> sleepFade;
    QTimer sleepFallback;
    void updateSleep();
    void sleepExpired();
    void fadeForSleep(double from);
    void stopForSleep();
    void placeSleepFade();
    void removeSleepFade();
    void openAdjacent(int direction);
    void openEpisode(int index, const std::function<void()> &opened);
    // For a worker that asks mpv.
    std::shared_ptr<mpv_handle> newClient() const;
    // Old is what the record had for it before.
    void attachGenerated(const GeneratedSubtitle &track, const GeneratedSubtitle &old, bool select, const GeneratedSubtitle::Attached &done);
    bool showGenerated(const GeneratedSubtitle &track, const GeneratedSubtitle &old, bool select);
    Tracks listTracks(const mpv_node &tracks) const;
    void readTracks(const mpv_node &tracks);
    int level = 80, unmuted = 80;
    // A louder volume can wait for sound that mpv has buffered.
    QTimer volumeRise;
    void raiseVolume();
    DelayedSettings settings;
    int speedSteps = 1000;
    void drain();
    void load();
    void startPreview(bool draft);
    void decoded(const QByteArray &data);
    void showPreview(qint64 usec, const QImage &image, bool draft = false);
    void command(const QStringList &arguments);
    const bool headless;
    // libass can open the fallback on any cue, until the video deck is gone.
    std::optional<QTemporaryDir> subtitleConfig;
    std::vector<std::unique_ptr<Deck>> decks;
    Deck *active = nullptr, *outgoing = nullptr;
    std::optional<Next> next;
    AudioEqualizer::Sound sound;
    int crossfade = 0;
    // Where playback of this file began, and whether it has no track to blend into.
    double startedAt = 0;
    // The position by which the previous track has faded out.
    double blendEnd = 0;
    // The fades of the blend that is playing, so they can change shape.
    struct Blend { double fadeOutStart = 0, fadeInStart = 0, length = 0; bool linear = false; };
    std::optional<Blend> blend;
    bool findingNext = false, noBlend = false;
    // Whether the pending folder scan opens what follows the finished file.
    bool advanceAfterScan = false;
    // Whether Previous or Next is waiting for the folder.
    bool stepping = false;
    // Outputs change in bursts, and mpv can move to another one by itself.
    QTimer outputSettling{this}, devicesSettling{this};
    bool outputMissing = false, noticeDismissed = false;
    // Where the sound stopped.
    double silentFrom = 0;
    PreviewImages *images;
    QString file;
    // What its drive said about it when it opened. The record is only current until then.
    MediaFile media;
    // The file to open, the one to blend into, this file's tracks, and its folder.
    DriveQuestion choosing, dragging, following, restoring, scanning;
    // Subtitles to load, and screenshots.
    DriveQuestions adding, capturing;
    void applyTextScale(quint64 reply = 0);
    void textScaleForScreenshot();
    void screenshotTaken();
    double panelTextScale = 0;
    // Screenshots mpv still has to take, and those it hasn't saved yet.
    int shotsToTake = 0, shotsToSave = 0;
    bool plainTextScale = false;
    // How often the viewer has chosen subtitles.
    int subtitleChoices = 0;
    bool ready = false;
    QCache<qint64, QImage> thumbnails{48};
    QTimer refine;
    MediaProcess *decoder = nullptr;
    bool decodingDraft = false;
    double demuxerStart = 0, framesPerSecond = 0;
    qint64 desiredUsec = -1, decodingUsec = -1;
    QString decodingFile;
    unsigned revision = 0;
};
