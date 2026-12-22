#pragma once
#include <QObject>
#include <QString>
#include <QtGlobal>
#include <cmath>

struct mpv_handle;
class Playback;

// The rules of an A–B loop, without a player.
struct LoopRange {
    enum class Stage { Off, Pending, Looping };
    // Seeks that land this close to an end still count as inside.
    static constexpr double slack = .05;
    // The shortest passage a drag can leave.
    static constexpr double gap = .1;
    // Seconds an end moves for each pixel of a drag.
    static constexpr double perPixel = .1;
    double start = -1, end = -1;
    Stage stage = Stage::Off;

    Stage next() const { return stage == Stage::Off ? Stage::Pending : stage == Stage::Pending ? Stage::Looping : Stage::Off; }
    // Marks the start, then the end, then clears. Returns false when the end would be at or before the start.
    bool cycle(double time) {
        switch (stage) {
        case Stage::Off: start = time; stage = Stage::Pending; return true;
        case Stage::Pending:
            if (time <= start) return false;
            end = time;
            stage = Stage::Looping;
            return true;
        case Stage::Looping: clear(); return true;
        }
        return false;
    }
    void clear() { *this = {}; }
    // Whether a seek to target keeps the loop. A pending start lets the person seek ahead to the end.
    bool keeps(double target) const {
        if (stage == Stage::Off) return false;
        if (target < start - slack) return false;
        return stage == Stage::Pending || target <= end + slack;
    }
    // Moves one end of a running loop, inside the file and at least gap from the other end.
    void adjust(bool atEnd, double time, double duration) {
        if (stage != Stage::Looping || !std::isfinite(time)) return;
        if (atEnd) end = qBound(start + gap, time, qMax(start + gap, duration));
        else start = qBound(0., time, end - gap);
    }
    // Where an end goes after a drag of pixels from where it was pressed.
    static double dragged(double pressed, double pixels) { return pressed + pixels * perPixel; }
};

// The A–B loop of the open file. mpv repeats the passage once both ends exist.
class ABLoop final : public QObject {
    Q_OBJECT
    Q_PROPERTY(double start READ start NOTIFY changed)
    Q_PROPERTY(double end READ end NOTIFY changed)
    Q_PROPERTY(bool pending READ pending NOTIFY changed)
    Q_PROPERTY(bool looping READ looping NOTIFY changed)
    // The mini player has room for a few words only.
    Q_PROPERTY(QString shortNotice MEMBER shortNotice NOTIFY changed)
public:
    explicit ABLoop(Playback &player);
    double start() const { return range.start; }
    double end() const { return range.end; }
    bool pending() const { return range.stage == LoopRange::Stage::Pending; }
    bool looping() const { return range.stage == LoopRange::Stage::Looping; }
    bool active() const { return range.stage != LoopRange::Stage::Off; }
    Q_INVOKABLE void cycle();
    // A handle drag moves its end by pixels from where it was pressed, then puts the playhead
    // back inside the passage.
    Q_INVOKABLE void grab(bool atEnd);
    Q_INVOKABLE void drag(double pixels);
    Q_INVOKABLE void finishAdjust();
    // Clears the loop when a seek leaves the passage.
    void judge(double target);
    // Clears the loop without a notice, as when another file opens.
    void reset();
    // Seeks the loop or the player makes on their own keep the loop.
    bool exempt = false;
signals:
    void changed();
private:
    void notify(const QString &text, const QString &brief);
    void apply();
    void release();
    double now() const;
    Playback &player;
    LoopRange range;
    mpv_handle *owner = nullptr;
    QString shortNotice;
    bool draggingEnd = false;
    double pressed = -1;
};
