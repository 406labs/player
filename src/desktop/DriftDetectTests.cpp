#include "DriftDetect.h"
#include <QRandomGenerator>
#include <QtEndian>
#include <cmath>
#include <cstdio>

using namespace DriftDetect;

// Lines with natural lengths and pauses, in subtitle time.
static QList<Cue> lines(QRandomGenerator &random, double until) {
    QList<Cue> cues;
    for (double t = 5; t < until;) {
        const double length = 1 + random.bounded(3.);
        cues.append({t, t + length});
        t += length + .3 + random.bounded(6.);
    }
    return cues;
}

// Speech where the lines say it is, at a given timing, with missed words,
// music and effects mixed in. Optionally a cut moves the second half.
static QList<float> audio(QRandomGenerator &random, const QList<Cue> &cues, double rate, double offset,
                          double seconds, double jumpAfter = INFINITY, double jump = 0) {
    QList<float> decibels(qsizetype(seconds / frameSeconds));
    for (auto &value : decibels) value = float(-45 + random.bounded(4.) + (random.bounded(1.) < .15 ? 20 : 0));
    for (const auto &cue : cues) {
        const double moved = cue.start >= jumpAfter ? jump : 0;
        const auto a = qsizetype((cue.start * rate + offset + moved) / frameSeconds);
        const auto b = qsizetype((cue.end * rate + offset + moved) / frameSeconds);
        for (auto i = std::max<qsizetype>(a, 0); i < std::min(b, decibels.size()); ++i)
            if (random.bounded(1.) < .7) decibels[i] = float(-25 + random.bounded(8.));
    }
    return speech(decibels);
}

int main() {
    auto check = [](bool ok, const char *description) {
        if (!ok) std::fprintf(stderr, "FAIL %s\n", description);
        return ok;
    };
    QRandomGenerator random(7);
    bool ok = true;

    // Frames come out the same however the stream is split.
    // The last one only has sound that mono would cancel out.
    QByteArray pcm(frameSamples * 4 * 3 + 50, 0);
    for (int i = 0; i < frameSamples; ++i) {
        qToLittleEndian(qint16(i % 2 ? 16384 : -16384), pcm.data() + 4 * i);
        qToLittleEndian(qint16(i % 2 ? 8192 : -8192), pcm.data() + 4 * (2 * frameSamples + i) + 2);
    }
    Energy whole, pieces;
    whole.feed(pcm);
    pieces.feed(pcm.left(7));
    pieces.feed(pcm.mid(7, 401));
    pieces.feed(pcm.mid(408));
    const auto frames = whole.decibels();
    ok &= check(frames.size() == 3 && frames == pieces.decibels(), "frames independent of read sizes");
    ok &= check(std::abs(frames.first() - 10 * std::log10(.25)) < .01 && frames.at(1) < -90, "frame power in decibels");
    ok &= check(std::abs(frames.at(2) - 10 * std::log10(.0625)) < .01, "sound inverted in one channel counts");
    double mean = 0;
    const auto centred = speech({-40, -40, -10, -40, -12, -40});
    for (const auto value : centred) mean += value;
    ok &= check(std::abs(mean) < 1e-4 && centred.at(2) > centred.at(0), "speech is centred and rises with sound");

    // A release 2.5% faster, with subtitles a second late: about 50 s off by the end.
    const auto cues = lines(random, 2550);
    const auto drifting = audio(random, cues, .975, -1, 2500);
    const auto found = detect(drifting, cues);
    // Where the result puts a line, against where the audio has it.
    const auto place = [](const Result &r, double start) {
        double time = start * r.rate + r.offset;
        for (const auto &jump : r.jumps) if (jump.cueStart <= start) time += jump.delta;
        return time;
    };
    const auto error = [&](const Result &r, double jumpAfter = INFINITY, double jump = 0) {
        double worst = 0;
        for (const auto &cue : cues)
            worst = std::max(worst, std::abs(place(r, cue.start) - (cue.start * .975 - 1 + (cue.start >= jumpAfter ? jump : 0))));
        return worst;
    };
    ok &= check(found.outcome == Outcome::Found && error(found) < .3 && found.score > 2 * found.runnerUp,
                "finds speed and offset across the whole track");
    std::fprintf(stderr, "found %.4f %+.2f score %.2f runner-up %.2f jumps %d worst %.2f\n",
                 found.rate, found.offset, found.score, found.runnerUp, int(found.jumps.size()), error(found));
    ok &= check(found.jumps.isEmpty(), "a steady drift needs no jumps");

    const auto &line = cues.at(300);
    const auto pinned = detect(drifting, cues, Pin{line.start, line.start * .975 - 1});
    ok &= check(pinned.outcome == Outcome::Found && std::abs(pinned.rate - .975) < .0005 && error(pinned) < .3
                && std::abs(place(pinned, line.start) - (line.start * .975 - 1)) < 1e-6,
                "fits the speed through a pinned line and keeps it in place");

    // Shifts from a line onward stay applied on top of the fitted timing.
    auto shifted = cues;
    for (auto &cue : shifted) if (cue.start >= 1000) cue.shift = 3;
    const auto withShift = detect(audio(random, cues, .975, -1, 2500, 1000, 3), shifted);
    ok &= check(withShift.outcome == Outcome::Found && error(withShift) < .3 && withShift.jumps.isEmpty(),
                "keeps shifts from a line onward");

    const auto steady = detect(audio(random, cues, 1, 2, 2600), cues);
    ok &= check(steady.outcome == Outcome::Found && std::abs(steady.rate - 1) < .0005 && std::abs(steady.offset - 2) < .3 &&
                steady.leadIn < .2, "reports an offset without drift");

    // Lines shown 0.6 s before anyone speaks, ending with the speech: on time, not early.
    // Own noise, so that the cases below see the same audio as before.
    QRandomGenerator leadRandom(11);
    auto ahead = cues;
    for (auto &cue : ahead) cue.start -= .6;
    const auto onTime = detect(audio(leadRandom, cues, 1, 0, 2600), ahead);
    std::fprintf(stderr, "lead-in %+.2f, %.2f\n", onTime.offset, onTime.leadIn);
    ok &= check(onTime.outcome == Outcome::Found && onTime.offset - onTime.leadIn < .3 && onTime.offset > -.3,
                "a reading lead-in fits without moving the lines");
    // The same lines two seconds late still move, keeping their lead-in.
    const auto late = detect(audio(leadRandom, cues, 1, 2, 2600), ahead);
    ok &= check(late.outcome == Outcome::Found && std::abs(late.offset - late.leadIn - 2) < .3,
                "lines with a lead-in that are also late still move");

    // Unrelated audio has no clear answer.
    const auto other = lines(random, 2550);
    ok &= check(detect(audio(random, other, .975, -1, 2500), cues).outcome == Outcome::Unclear, "unrelated audio is unclear");
    ok &= check(detect(QList<float>(100000, 0), cues).outcome == Outcome::Unclear, "silence is unclear");

    // This release was edited differently at two breaks: lines move from there on.
    auto edited = audio(random, cues, .975, -1, 2500, 700, 1.5);
    const auto later = audio(random, cues, .975, -1 + 1.5, 2500, 1800, -4);
    for (auto i = qsizetype(1800 * .975 / frameSeconds); i < edited.size(); ++i) edited[i] = later.at(i);
    const auto cut = detect(edited, cues);
    double worst = 0;
    for (const auto &cue : cues) {
        const double truth = cue.start * .975 - 1 + (cue.start >= 700 ? 1.5 : 0) + (cue.start >= 1800 ? -4 : 0);
        worst = std::max(worst, std::abs(place(cut, cue.start) - truth));
    }
    std::fprintf(stderr, "edited %.4f %+.2f jumps %d worst %.2f\n", cut.rate, cut.offset, int(cut.jumps.size()), worst);
    ok &= check(cut.outcome == Outcome::Found && worst < .3 && cut.jumps.size() == 2,
                "adds a jump where this release was edited differently");

    ok &= check(detect(drifting, cues.mid(0, 20)).outcome == Outcome::Unclear, "too few lines");

    // A broadcast capture whose lines already lead their words, more after each break.
    Result leading;
    leading.offset = .17;
    leading.leadIn = 1;
    leading.jumps = {{480, .2}, {910, .08}};
    const auto kept = settle(leading, 0);
    ok &= check(kept.offset == 0 && kept.jumps.isEmpty(), "lines that lead their words stay put across jumps");
    leading.leadIn = .25;
    const auto closer = settle(leading, 0);
    ok &= check(closer.offset == 0 && closer.jumps.size() == 2 && std::abs(closer.jumps.at(0).delta - .12) < 1e-9 &&
                std::abs(closer.jumps.at(1).delta - .08) < 1e-9, "a stretch moves only past the lead-in");
    const auto behind = settle(leading, .5);
    ok &= check(std::abs(behind.offset - .17) < 1e-9 && behind.jumps.size() == 2, "late lines move all the way");
    return ok ? 0 : 1;
}
