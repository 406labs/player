#include "TranscriptionDialogue.h"
#include <QCoreApplication>
#include <QRegularExpression>

#define CHECK(test) do { if (!(test)) { qCritical("Failure at %d: %s", __LINE__, #test); return 1; } } while (0)

using namespace TranscriptionCues;

// Expects exactly one continuation, the way it was said.
struct Script : Listener {
    QString said;
    double certainty = 5;
    int opened = 0, failAt = -1;
    qsizetype at = 0;

    explicit Script(const QString &said) : said(said) {}
    bool open(int, int) override { ++opened; at = 0; return true; }
    bool say(const QString &text) override {
        if (failAt >= 0 && at >= failAt) return false;
        // Going on without the dash that was expected.
        if (text != " -" && QStringView(said).mid(at).startsWith(QString(" -"))) at += 2;
        at += text.size();
        return true;
    }
    double chance(const QString &text) override {
        const auto rest = QStringView(said).mid(at);
        return (text.isEmpty() ? rest.isEmpty() : rest.startsWith(text)) ? certainty : 0;
    }
};

// One token per word, a fifth of a second apart.
Segment heard(const QString &text, int start = 0) {
    Segment line{start, start, text, {}};
    for (qsizetype from = 0, to; from < text.size(); from = to) {
        to = text.indexOf(' ', from + 1);
        if (to < 0) to = text.size();
        line.tokens.append({text.mid(from, to - from).toUtf8(), line.end + 100});
        line.end += 200;
    }
    return line;
}

QString words(const QString &text) {
    static const QRegularExpression other(R"([^\p{L}\p{N}]+)");
    return QString(text).remove(other).toLower();
}

int dialogue() {
    const auto run = [](const QString &line, const QString &said, const QByteArray &language = "en") {
        Segments lines{heard(line)};
        Script script(said);
        annotate(lines, language, script);
        return lines.first();
    };
    const auto exchange = run(" when do we leave at noon", " - When do we leave? - At noon.");
    CHECK(exchange.text == " When do we leave? At noon." && exchange.turns.size() == 1);
    CHECK(exchange.start == 0 && exchange.end == 1200 && exchange.tokens.size() == 6);
    const auto before = heard(" when do we leave at noon");
    QByteArray bytes;
    for (int i = 0; i < 6; ++i) {
        CHECK(exchange.tokens[i].time == before.tokens[i].time);
        bytes += exchange.tokens[i].bytes;
    }
    CHECK(bytes == exchange.text.toUtf8());
    const auto cues = layout({exchange}, 3000);
    CHECK(cues.size() == 1 && cues.first().text == "– When do we leave?\n– At noon.");
    CHECK(valid(render(cues), 3000));

    // Two sentences from one person, a pause and a line wrap stay as they are.
    const auto alone = run(" when do we leave at noon", " - When do we leave? At noon.");
    CHECK(alone.text == exchange.text && alone.turns.isEmpty());
    CHECK(!layout({alone}, 3000).first().text.contains("–"));
    CHECK(run(" and then we went home", " - And then we went home").text == " And then we went home");
    const auto name = run(" ask mr ross again", " - Ask Mr. Ross again.");
    CHECK(name.text == " Ask Mr. Ross again." && name.turns.isEmpty());

    // An uncertain change isn't marked, but its punctuation still helps.
    Segments doubtful{heard(" when do we leave at noon")};
    Script unsure(" - When do we leave? - At noon.");
    unsure.certainty = 2;
    annotate(doubtful, "en", unsure);
    CHECK(doubtful.first().text == exchange.text && doubtful.first().turns.isEmpty());

    // A failure partway through leaves the passage untouched.
    Segments failed{heard(" when do we leave at noon")};
    Script broken(" - When do we leave? - At noon.");
    broken.failAt = 12;
    annotate(failed, "en", broken);
    CHECK(failed.first().text == " when do we leave at noon" && failed.first().turns.isEmpty());

    // Sentences with their own cues don't need another listen.
    Segments slow{heard(" Wait."), heard(" We should talk about the contract first.", 3000)};
    Script unused("");
    annotate(slow, "en", unused);
    CHECK(unused.opened == 0);

    const auto marked = run(" Really? Yeah.", " - Really? - Yeah.");
    CHECK(marked.text == " Really? Yeah." && layout({marked}, 2000).first().text == "– Really?\n– Yeah.");
    const auto dashed = run(" - Really? - Yeah.", " - Really? Yeah.");
    CHECK(dashed.text == " Really? Yeah." && dashed.turns == QList<int>{9});
    const auto spanish = run(" cuándo nos vamos al mediodía", " - ¿Cuándo nos vamos? - Al mediodía.", "es");
    CHECK(spanish.text == " ¿Cuándo nos vamos? Al mediodía." && spanish.turns.size() == 1);
    const auto japanese = run("水?水だ", " - 水? - 水だ", "ja");
    CHECK(japanese.text == "水?水だ" && layout({japanese}, 2000).first().text == "– 水?\n– 水だ");
    const auto chinese = run("小姐 你醒了", " - 小姐 你醒了", "zh");
    CHECK(chinese.text == "小姐 你醒了" && chinese.turns.isEmpty());

    // Lines stay narrow, whole sentences share a cue, and no word is lost or moved.
    auto wide = heard(" Where were you when the lights went out? At home with my family all night. Really? Yes.");
    for (const auto *next : {"At home", "Really", "Yes"}) wide.turns.append(int(wide.text.indexOf(next)));
    QString joined;
    for (const auto &cue : layout({wide}, 6000)) {
        const auto rows = cue.text.split('\n');
        joined += cue.text;
        for (const auto &row : rows) CHECK(row.size() <= 42);
        CHECK(!rows.first().startsWith("–") || (rows.size() == 2 && rows.last().startsWith("–")));
    }
    CHECK(joined.contains("– Really?\n– Yes.") && words(joined) == words(wide.text));
    return 0;
}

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
    if (dialogue()) return 1;
    CHECK(valid(render(aligned), 52000));
    CHECK(!valid(render(aligned), 40000));
    CHECK(!valid(QByteArray("broken\n"), 40000));
    CHECK(!valid(render({{1, 900, "one"}, {800, 1200, "two"}}), 2000));
    CHECK(!valid(render({}), 2000));
    CHECK(!valid(render(aligned).replace("you", "\xff"), 52000));
    CHECK(!valid(render(aligned) + "truncated", 52000));
    return 0;
}
