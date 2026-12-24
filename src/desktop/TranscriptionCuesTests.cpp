#include "TranscriptionCues.h"
#include <QCoreApplication>

#define CHECK(test) do { if (!(test)) { qCritical("Failure at %d: %s", __LINE__, #test); return 1; } } while (0)

using namespace TranscriptionCues;
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    CHECK(beams("ja", false) == QList<int>{8});
    CHECK(beams("en", false) == QList<int>{5});
    CHECK(beams("ja", true) == QList<int>({5, 8}) && beams("es", true) == QList<int>({5, 8}));
    const auto speech = [](int, int) { return Speech::Present; };
    const Segments primary{{0, 1000, "Previous"}, {21000, 22000, "After"}};
    const Segments extra{{0, 1450, "new first"}, {1500, 1900, "second"}, {3400, 4500, "third"}};
    auto result = enhance(primary, extra, speech);
    CHECK(result.lines.size() == 5 && result.lines[1].start == 1000 && result.lines[3].end == 4500);
    Segments shorter = primary;
    shorter[1].start--;
    CHECK(enhance(shorter, extra, speech).lines.size() == 2);
    for (const QString &bad : {"ＮＥＷ first!", "previous.", "abcabcabc", "heeeeey", "あい"}) {
        auto edited = extra;
        edited[1].text = bad;
        CHECK(enhance(primary, edited, speech).lines.size() == 2);
    }
    for (const Segment &bad : Segments{{1000, 1299, "short"}, {1450, 8500, "long"}, {1400, 1800, "overlap"}}) {
        auto edited = extra;
        edited[1] = bad;
        CHECK(enhance(primary, edited, speech).lines.size() == 2);
    }
    const Segments repeat{{2000, 6000, "Yes."}, {6400, 12000, "YES"}, {12000, 12000, "yes!"}, {12000, 14000, "Keep"}};
    int from = 0, to = 0;
    result = enhance(repeat, {}, [&](int start, int end) { from = start; to = end; return Speech::Absent; });
    CHECK(result.lines.size() == 1 && result.lines.first().text == "Keep" && from == 1000 && to == 13000);
    CHECK(enhance(repeat, {}, speech).lines.size() == 4);
    result = enhance(repeat, {}, [](int, int) { return Speech::Unknown; });
    CHECK(result.lines.size() == 4 && result.warning);

    const Segments conversation{
        {30000, 50020, " I see you.", {{" I", 49400}, {" see", 49600}, {" you", 49820}, {".", 50000}}},
        {50020, 52000, "Hello!", {{"Hello!", 50200}}}};
    auto aligned = layout(conversation, 52000);
    CHECK(aligned.size() == 2 && aligned[0].start > 49000 && aligned[0].end <= aligned[1].start);
    CHECK(aligned[1].start >= 50000 && aligned[1].start < 50300 && aligned[1].end <= 52000);
    const Segments pause{{0, 6000, "Wait. Two words.", {{"Wait.", 100}, {" Two", 4900}, {" words.", 5450}}}};
    const auto split = layout(pause, 6000);
    CHECK(split.size() == 2 && split[0].end < 2600 && split[1].start > 4600);
    const auto raw = layout({{40, 810, "Test"}, {810, 810, "bad"}, {2000, 2100, " "}}, 3000);
    CHECK(raw.size() == 1 && raw[0].start == 40 && raw[0].end == 810 && raw[0].text == "Test");
    const QString longLine = "A line with no reliable word times can still wrap at a word boundary.";
    const auto wrapped = layout({{150, 3120, longLine}}, 4000);
    CHECK(wrapped.size() == 1 && wrapped[0].start == 150 && wrapped[0].end == 3120);
    CHECK(wrapped[0].text.contains('\n') && wrapped[0].text.simplified() == longLine);
    for (const auto &row : wrapped[0].text.split('\n')) CHECK(row.size() <= 42);
    const auto beyond = layout({{30, 810, "Test", {{"Test", 20000}}}}, 3000);
    CHECK(beyond.size() == 1 && beyond.first().start == 30 && beyond.first().end == 810);
    for (const QString text : {QStringLiteral("「ちょっと待ってください！」何も知らない彼には、その言葉がとても不思議に聞こえた。"),
                              QStringLiteral("他走过来，说：“明天我们再见！”"), QStringLiteral("¡Sí! ¿Cuándo? 👩🏽‍💻")}) {
        auto bytes = text.toUtf8();
        auto pieces = layout({{0, 6000, text, {{bytes.left(1), 700}, {bytes.mid(1), 900}}}}, 6000);
        QString joined;
        for (const auto &piece : pieces) joined += piece.text;
        CHECK(joined.remove('\n').remove(' ') == QString(text).remove(' '));
        CHECK(valid(render(pieces), 6000));
    }
    CHECK(valid(render(aligned), 52000));
    CHECK(!valid(render(aligned), 40000));
    CHECK(!valid(QByteArray("broken\n"), 40000));
    CHECK(!valid(render({{1, 900, "one"}, {800, 1200, "two"}}), 2000));
    CHECK(!valid(render({}), 2000));
    CHECK(!valid(render(aligned).replace("you", "\xff"), 52000));
    CHECK(!valid(render(aligned) + "truncated", 52000));
    return 0;
}
