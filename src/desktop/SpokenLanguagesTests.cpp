#include "SpokenLanguages.h"
#include <QDebug>
#include <cmath>

#define CHECK(test) do { if (!(test)) { qCritical("Failure at %d: %s", __LINE__, #test); return 1; } } while (0)

using namespace SpokenLanguages;

namespace {
constexpr int en = 0, es = 1, ja = 2;

// Speech is a tone here, with a pause wherever someone takes a breath.
std::vector<float> speech(int length, const QList<int> &breaths) {
    std::vector<float> result(size_t(length) * 16);
    for (size_t i = 0; i < result.size(); ++i) result[i] = .3f * std::sin(float(i) * .1f);
    for (const int at : breaths) std::fill_n(result.begin() + at * 16, 300 * 16, 0.f);
    return result;
}

Pieces heard(const QList<std::vector<float>> &chances, int length = 5000) {
    Pieces result;
    for (const auto &chance : chances) result.append({int(result.size()) * length, int(result.size() + 1) * length, chance});
    return result;
}

QString spelled(const Parts &parts) {
    QStringList result;
    for (const auto &part : parts) result << QString("%1-%2:%3").arg(part.start / 1000).arg(part.end / 1000).arg(part.language);
    return result.join(' ');
}

TranscriptionCues::Segment line(int start, int end, const QList<std::pair<int, QByteArray>> &tokens) {
    TranscriptionCues::Segment result{start, end, {}, {}};
    QByteArray text;
    for (const auto &[time, bytes] : tokens) {
        result.tokens.append({bytes, time, 1});
        text += bytes;
    }
    result.text = QString::fromUtf8(text);
    return result;
}

int pieces() {
    const auto audio = speech(30000, {4000, 9500, 14000, 20000, 25000});
    const auto cuts = cut(audio, careful);
    CHECK(cuts.size() == 6 && cuts.first().start == 0 && cuts.last().end == 30000);
    const QList<int> breaths{4000, 9500, 14000, 20000, 25000};
    for (int i = 0; i < 5; ++i) {
        CHECK(cuts[i].end >= breaths[i] && cuts[i].end <= breaths[i] + 300);
        CHECK(cuts[i+1].start == cuts[i].end && cuts[i].heard.empty());
    }
    // Someone who never pauses is cut anyway.
    for (const auto size : {careful, fine})
        for (const auto &piece : cut(speech(61234, {}), size)) CHECK(piece.end - piece.start >= size.shortest && piece.end - piece.start <= size.longest + 50);
    CHECK(cut(speech(61234, {}), fine).last().end == 61234);
    CHECK(cut(speech(2000, {}), careful).size() == 1 && cut({}, fine).size() == 1);
    return 0;
}

int doubts() {
    CHECK(doubtful({}, en).isEmpty());
    // Nothing else is heard in most videos, so nobody listens again.
    CHECK(doubtful(heard({{.99f, .01f, 0}, {.97f, .02f, .01f}, {}}), en).isEmpty());
    CHECK(doubtful(heard({{.99f, .01f, 0}, {.9f, .1f, 0}, {.2f, .1f, .7f}, {.94f, 0, .06f}}), en) == QList<int>({1, 2, 3}));
    // Music sounds like many languages at once. A short scene comes before it, however likely it seems.
    CHECK(doubtful(heard({{.03f, .8f, .02f}, {.8f, .18f, .01f}}), en) == QList<int>({1, 0}));
    // An unknown language counts too when the main one was only assumed.
    CHECK(doubtful(heard({{.99f, .01f, 0}}), es) == QList<int>{0});
    // A concert can sound like anything. That costs no more than a short video.
    CHECK(doubtful(heard(QList<std::vector<float>>(500, {.5f, .3f, .2f})), en).size() == 8);

    // With Spanish found, one line of it is enough to listen again, and so is another language that's clear.
    const Pieces windows{{0, 30000, {.98f, .02f, 0}}, {30000, 58000, {.9995f, .0005f, 0}}, {58000, 88000, {.9f, 0, .1f}}, {88000, 90000, {}}};
    const auto worth = [&](int start, int end, const QList<int> &found) { return possible({start, end}, windows, en, found); };
    CHECK(worth(1000, 4000, {es}) && !worth(1000, 4000, {ja}) && !worth(31000, 34000, {es}) && !worth(31000, 34000, {es, ja}));
    CHECK(worth(29000, 32000, {es}) && worth(60000, 63000, {es}) && worth(57000, 59000, {es}));
    // Nobody knows about these.
    CHECK(worth(88000, 90000, {ja}) && worth(90000, 93000, {ja}));
    return 0;
}

int languages() {
    const std::vector<float> english{.98f, .01f, .01f}, spanish{.01f, .98f, .01f}, japanese{.01f, .01f, .98f}, unclear{.4f, .35f, .25f};
    const auto accepted = [](const Pieces &pieces, int main, const Chances &silence = {}) { return SpokenLanguages::accepted(pieces, main, silence); };
    const auto follow = [](const Pieces &pieces, const QList<int> &languages, const Chances &silence = {}) { return SpokenLanguages::follow(pieces, languages, silence); };
    CHECK(accepted(heard({english, spanish, spanish, english}), en) == QList<int>{es});
    CHECK(accepted(heard({english, spanish, spanish, english}), es).isEmpty());
    // A name, a shout or a song that's only heard once doesn't bring in a language.
    CHECK(accepted(heard({english, spanish, english, spanish, english}), en).isEmpty());
    CHECK(accepted(heard({english, spanish, japanese, english}), en).isEmpty());
    CHECK(accepted(heard({english, {.2f, .79f, .01f}, {.2f, .79f, .01f}, english}), en).isEmpty());
    CHECK(accepted(heard({spanish, {}, spanish}), en).isEmpty());
    CHECK(accepted(heard({spanish, spanish, japanese, japanese, spanish, spanish}), en) == QList<int>({es, ja}));
    // Shorter pieces have to agree for just as long.
    CHECK(accepted(heard({english, spanish, spanish, english}, 2500), en).isEmpty());
    CHECK(accepted(heard({english, spanish, spanish, spanish, english}, 2500), en) == QList<int>{es});
    // This model hears English when nobody speaks, so music doesn't count. Speech does.
    const Chances silence{.8f, .05f, .02f}, music{.9f, .05f, .02f};
    CHECK(accepted(heard({japanese, music, music, japanese}), ja) == QList<int>{en});
    CHECK(accepted(heard({japanese, music, music, japanese}), ja, silence).isEmpty());
    CHECK(accepted(heard({japanese, english, english, japanese}), ja, silence) == QList<int>{en});
    CHECK(accepted(heard({english, spanish, spanish, english}), en, silence) == QList<int>{es});
    CHECK(spelled(follow(heard({japanese, music, english, japanese}), {ja, en}, silence)) == "0-10:2 10-15:0 15-20:2");

    CHECK(spelled(follow(heard({english, english, spanish, spanish, spanish, english}), {en, es})) == "0-10:0 10-25:1 25-30:0");
    // Once a language is known, one very sure piece is enough.
    CHECK(spelled(follow(heard({english, spanish, spanish, english, spanish, english}), {en, es})) == "0-5:0 5-15:1 15-20:0 20-25:1 25-30:0");
    // Unless it's short and alone. That's how a shout sounds, even in a video that has a song in this language.
    const auto quick = [&](const QList<std::vector<float>> &chances) { return spelled(follow(heard(chances, 3000), {en, es})); };
    CHECK(quick({english, spanish, english, english}) == "0-12:0" && quick({english, spanish, spanish, english}) == "0-3:0 3-9:1 9-12:0");
    CHECK(quick({spanish, english, spanish, english}) == "0-3:1 3-6:0 6-9:1 9-12:0");
    CHECK(quick({spanish, english, english, english, english, english, spanish}) == "0-3:1 3-18:0 18-21:1");
    CHECK(quick({spanish, english, english, english, english, english, english, spanish, spanish}) == "0-21:0 21-27:1");
    // A name that's shouted right before a song in its language isn't part of the song.
    CHECK(quick({english, spanish, english, spanish, spanish, spanish, spanish, spanish, spanish}) == "0-9:0 9-27:1");
    // Several shouts together can sound quite clear, but never very sure. Speech does at least once.
    const std::vector<float> shout{.05f, .85f, .1f};
    CHECK(quick({english, shout, shout, shout, english}) == "0-15:0" && quick({english, shout, spanish, shout, english}) == "0-3:0 3-12:1 12-15:0");
    // Music after a shout doesn't make it speech.
    CHECK(quick({english, spanish, unclear, unclear, unclear, english}) == "0-18:0");
    // Neither do screams between two shouts. Speech with music under it has more clear pieces.
    CHECK(quick({english, spanish, unclear, unclear, unclear, unclear, spanish, english}) == "0-24:0");
    CHECK(quick({english, spanish, unclear, unclear, spanish, unclear, spanish, english}) == "0-3:0 3-21:1 21-24:0");
    // Unclear pieces go with their neighbors, and between two languages with the main one.
    CHECK(spelled(follow(heard({spanish, unclear, spanish}), {en, es})) == "0-15:1");
    CHECK(spelled(follow(heard({english, unclear, spanish}), {en, es})) == "0-10:0 10-15:1");
    CHECK(spelled(follow(heard({spanish, unclear, english}), {en, es})) == "0-5:1 5-15:0");
    // A language that wasn't accepted changes nothing.
    CHECK(spelled(follow(heard({english, japanese, spanish, spanish}), {en, es})) == "0-10:0 10-20:1");
    CHECK(spelled(follow(heard({unclear, unclear}), {en, es})) == "0-10:0");
    // Where nobody listened again, it's the main language.
    CHECK(spelled(follow(heard({spanish, {}, spanish}), {en, es})) == "0-5:1 5-10:0 10-15:1");
    // The language in the file can be wrong.
    CHECK(spelled(follow(heard({japanese, japanese, unclear}), {en, ja})) == "0-15:2");
    return 0;
}

int lines() {
    const Segments original{line(1000, 4000, {{1000, " Good"}, {1500, " mor"}, {1700, "ning"}, {3000, " señ"}, {3300, "or"}}),
                            line(5000, 6000, {{5000, " Yes"}})};
    CHECK(clip(original, 0, 9000).size() == 2 && clip(original, 0, 9000)[0].text == original[0].text);
    auto part = clip(original, 0, 1600);
    // A word stays whole, however many tokens it has.
    CHECK(part.size() == 1 && part[0].text == " Good morning" && part[0].start == 1000 && part[0].end == 1600);
    part = clip(original, 1600, 5500);
    CHECK(part.size() == 2 && part[0].text == QString::fromUtf8(" señor") && part[0].start == 3000 && part[0].end == 4000);
    CHECK(part[1].end == 5500 && clip(original, 6000, 9000).isEmpty());
    // Japanese has no spaces, and a character can be split into two tokens.
    const Segments japanese{line(0, 3000, {{0, "\xe3\x81\xaf"}, {900, "\xe3\x81"}, {1100, "\x84"}, {2000, "\xe3\x81\xa7"}})};
    CHECK(clip(japanese, 0, 1000)[0].text == QString::fromUtf8("はい") && clip(japanese, 1000, 3000)[0].text == QString::fromUtf8("で"));
    // A word can seem to come after its line. The line still ends before the next one.
    const Segments late{line(1000, 2000, {{1000, " One"}, {2500, " two"}, {5000, " three"}}), line(2000, 3000, {{2100, " Four"}})};
    part = clip(late, 0, 4000);
    CHECK(part.size() == 2 && part[0].text == " One two" && part[0].end == 2000 && part[1].start == 2000);
    const Segments early{line(1000, 2000, {{1000, " One"}}), line(2000, 3000, {{100, " two"}, {1500, " three"}, {2500, " four"}})};
    part = clip(early, 1200, 4000);
    CHECK(part.size() == 1 && part[0].text == " three four" && part[0].start == 2000);
    // Without times for the words, a line belongs to where most of it is.
    const Segments untimed{{0, 4000, "Hello there", {}}};
    CHECK(clip(untimed, 0, 3000)[0].end == 3000 && clip(untimed, 3000, 9000).isEmpty());
    return 0;
}

int together() {
    const Parts parts{{0, 10000, en}, {10000, 14000, es}, {14000, 20000, en}, {20000, 26000, es}, {26000, 40000, ja},
                      {40000, 60000, es}, {60000, 70000, en}, {70000, 130000, es}, {130000, 133000, es}};
    const auto groups = batches(parts, es);
    CHECK(groups.size() == 4 && spelled(groups[0]) == "10-14:1 20-26:1" && spelled(groups[1]) == "40-60:1");
    CHECK(spelled(groups[2]) == "70-130:1" && spelled(groups[3]) == "130-133:1" && batches(parts, 7).isEmpty());
    std::vector<float> audio(133000 * 16);
    for (size_t i = 0; i < audio.size(); ++i) audio[i] = float(i / 16);
    const auto joined = join(audio, groups[0]);
    CHECK(joined.size() == 11000 * 16 && joined[0] == 10000 && joined[4500 * 16] == 0 && joined[5000 * 16] == 20000);
    // The second line runs across the pause, and the last word seems to be in the one at the end.
    const Segments spoken{line(500, 2000, {{500, " Hola"}}), line(3000, 7000, {{3000, " Buenos"}, {3900, " días"}, {5500, " Adiós"}}),
                          line(9000, 11500, {{9000, " Hasta"}, {11200, " luego"}})};
    const auto placed = restore(spoken, groups[0]);
    CHECK(placed.size() == 4 && placed[0].start == 10500 && placed[1].text == QString::fromUtf8(" Buenos días"));
    CHECK(placed[1].start == 13000 && placed[1].end <= 14000 && placed[2].text == QString::fromUtf8(" Adiós") && placed[2].start == 20500);
    CHECK(placed[3].end == 26000 && placed[3].tokens.last().time == 26000);
    // A model can write a row of signs for a sigh.
    CHECK(restore({line(500, 2000, {{500, " ("}, {900, "(("}}), line(2000, 3000, {{2000, " ¿3?"}})}, groups[0]).size() == 1);
    return 0;
}
}

int main() { return pieces() || doubts() || languages() || lines() || together(); }
