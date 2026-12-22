#include "ABLoop.h"
#include <QCoreApplication>
#include <cmath>

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const auto check = [](bool ok, const char *label) { if (!ok) qFatal("A-B loop check failed: %s", label); };
    const auto near = [](double a, double b) { return std::abs(a - b) < 1e-9; };
    using Stage = LoopRange::Stage;

    LoopRange loop;
    check(loop.stage == Stage::Off && loop.next() == Stage::Pending, "starts off and marks a start next");
    check(loop.cycle(60) && loop.stage == Stage::Pending && loop.start == 60 && loop.next() == Stage::Looping,
          "the first press marks the start");
    check(!loop.cycle(60) && loop.stage == Stage::Pending && loop.start == 60, "an end on the start is refused");
    check(!loop.cycle(55) && loop.stage == Stage::Pending && loop.start == 60, "an end before the start is refused");
    check(loop.cycle(68) && loop.stage == Stage::Looping && loop.start == 60 && loop.end == 68 && loop.next() == Stage::Off,
          "the second press marks the end and loops");
    check(loop.cycle(64) && loop.stage == Stage::Off && loop.start < 0 && loop.end < 0, "the third press clears both ends");

    loop.cycle(60);
    loop.cycle(68);
    for (double inside : {60., 64., 68.03, 59.97}) check(loop.keeps(inside), "a seek inside the passage keeps it");
    for (double outside : {73., 57., 68.2}) check(!loop.keeps(outside), "a seek outside the passage clears it");

    LoopRange pending;
    pending.cycle(60);
    check(pending.keeps(70) && pending.keeps(60) && pending.keeps(59.97), "a seek after the pending start keeps it");
    check(!pending.keeps(50), "a seek before the pending start clears it");
    check(!LoopRange{}.keeps(10), "nothing to keep without a loop");

    loop.adjust(true, 72, 100);
    check(loop.start == 60 && loop.end == 72, "dragging the end later widens the passage");
    loop.adjust(false, 75, 100);
    check(near(loop.start, 71.9) && loop.end == 72, "the start stops a tenth before the end");
    loop.adjust(false, -4, 100);
    check(loop.start == 0, "the start stops at the beginning of the file");
    loop.adjust(true, 130, 100);
    check(loop.end == 100, "the end stops at the end of the file");
    loop.adjust(true, -10, 100);
    check(near(loop.end, .1) && loop.start == 0, "the end stops a tenth after the start");
    loop.adjust(true, std::nan(""), 100);
    check(near(loop.end, .1), "an invalid time changes nothing");
    check(LoopRange::dragged(3, 20) == 5 && LoopRange::dragged(3, -10) == 2,
          "a drag moves an end a tenth of a second per pixel from where it was pressed");

    LoopRange off;
    off.adjust(true, 5, 100);
    check(off.stage == Stage::Off && off.end < 0, "nothing to drag without a loop");
    return 0;
}
