#include "TranscriptionCues.h"
#include "TranslationCues.h"
#include "ModelCatalog.h"
#include "translation/TranslationEngine.h"
#include <QCoreApplication>
#include <QJsonDocument>

#define CHECK(test) do { if (!(test)) { qCritical("Failure at %d: %s", __LINE__, #test); return 1; } } while (0)

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    TranslationCues cues;
    CHECK(!cues.read("no subtitles"));
    CHECK(cues.read("1\n00:00:01,500 --> 00:00:02,500\n<i>Are you\nready?</i>\n\n"
                    "2\n00:00:02,000 --> 00:00:04,000\n- Yes!\n– Let's go.\n\n"
                    "3\n00:00:05,000 --> 00:00:06,000\n{\\an8}Go.\n"));
    CHECK(cues.request() == R"([["Are you ready?"],["Yes!","Let's go."],["Go."]])");
    SubtitleTiming timing;
    timing.offset = .25;
    timing.rate = 1.1;
    timing.shiftFollowing(2., .5);
    const QByteArray response = R"([["「¿Listo?」"],["- ¡Sí!","Vamos."],["Ve。"]])";
    const auto srt = cues.render(response, "es", timing);
    CHECK(srt.isValidUtf8());
    CHECK(srt == "1\n00:00:01,900 --> 00:00:03,000\n«¿Listo?»\n\n"
                 "2\n00:00:02,950 --> 00:00:05,150\n– ¡Sí!\n– Vamos.\n\n"
                 "3\n00:00:06,250 --> 00:00:07,350\nVe.\n\n");
    CHECK(cues.render(response, "ja", {}).contains("「¿Listo?」"));
    CHECK(cues.render(QByteArray(response).replace("「¿Listo?」", "Dice「Hola」hoy"), "es", {})
          .contains("Dice «Hola» hoy"));
    CHECK(cues.render("[]", "es", {}).isEmpty());
    // Lines that aren't translated keep their line breaks and their style.
    cues.keep({true, false, true});
    CHECK(cues.request() == R"([["Yes!","Let's go."]])");
    CHECK(cues.render(R"([["¡Sí!","Vamos."]])", "es", {}) == "1\n00:00:01,500 --> 00:00:02,500\n<i>Are you\nready?</i>\n\n"
        "2\n00:00:02,000 --> 00:00:04,000\n– ¡Sí!\n– Vamos.\n\n3\n00:00:05,000 --> 00:00:06,000\n{\\an8}Go.\n\n");
    CHECK(cues.render(response, "es", {}).isEmpty());
    cues.keep({});
    CHECK(cues.render(R"([["x"],["y"],["z"]])", "es", {}).isEmpty());
    CHECK(cues.render(R"([["x"],["y","z"],["x\n\n1 --> 2"]])", "es", {}).isEmpty());
    CHECK(cues.render(R"([["x"],["y","z"],["{\\an8}z"]])", "es", {}).isEmpty());
    CHECK(cues.render(R"([["x"],["y","z"],[""]])", "es", {}).isEmpty());
    // Speakers separated in a generated track stay separate in its translation.
    TranscriptionCues::Segment exchange{0, 1200, " When do we leave? At noon.",
        {{" When", 100}, {" do", 300}, {" we", 500}, {" leave?", 700}, {" At", 900}, {" noon.", 1100}}};
    exchange.turns = {19};
    CHECK(cues.read(TranscriptionCues::render(TranscriptionCues::layout({exchange}, 3000))));
    CHECK(cues.request() == R"([["When do we leave?","At noon."]])");
    CHECK(cues.read(SubtitleTiming::styledSource(
        "Dialogue: 0,0:00:00.22,0:00:03.00,Default,,0,0,0,,{\\i1}- Yes, sir.\\N- Right.\n", nullptr)));
    CHECK(cues.request() == R"([["Yes, sir.","Right."]])");
    CHECK(cues.read("1\n00:00:00,000 --> 00:00:01,000\ncaf\xe9\n"));
    CHECK(cues.request().contains("café"));

    using namespace TranslationEngine;
    const auto tuning = ModelCatalog::translation().models.first().tuning;
    const Prompts prompts{tuning["lines"].toString(), tuning["line"].toString(), tuning["retry"].toString()};
    int calls = 0, progress = 0;
    QString request;
    auto result = translate({{"First", "Second"}, {"Third"}}, "English", "Spanish", prompts,
        [&](const QString &prompt, int) {
            ++calls;
            request = prompt;
            return QStringLiteral(R"json({"1.1":"Uno","1.2":"Dos","2":"Tres \"a\"."})json");
        }, [&](int n) { progress = n; });
    CHECK(progress == 100 && calls == 1 && result.retained == 0 && result.cues.size() == 2);
    CHECK(request.contains(R"("1.1":"First","1.2":"Second","2":"Third")"));
    CHECK(request.startsWith("Translate these English movie subtitles into Spanish.\n\n[Source]\n{\"1.1\""));
    // Subtitles can hold anything, including something like a placeholder,
    // and a template can leave one out.
    QStringList asked;
    translate({{"%2 of %1"}}, "English", "Spanish", {"%3", "%1to %2: %3", "%2 100% %9 %3"}, [&](const QString &prompt, int) {
        asked << prompt;
        return QString();
    }, [](int) {});
    CHECK(asked == QStringList({"English to Spanish: %2 of %1", "Spanish 100% %9 %2 of %1"}));
    CHECK(result.cues[0].join(", ") == "Uno, Dos" && result.cues[1].first() == "Tres \"a\".");
    for (const QString &invalid : QStringList{
             R"({"2":"Dos","1":"Uno"})", R"({"1":"Uno","1":"Dos"})", R"({"1":"Uno"})",
             R"({"1":"Uno","2":"Dos","3":"Tres"})", R"({"1":"Uno","2":"Dos"} extra)", "broken"}) {
        calls = 0;
        result = translate({{"A"}, {"B"}}, {}, "Spanish", prompts, [&](const QString &prompt, int) {
            if (++calls == 1) return invalid;
            return prompt.endsWith("A") ? QStringLiteral("Uno") : QStringLiteral("Dos");
        }, [](int) {});
        CHECK(calls == 3 && result.cues[0][0] == "Uno" && result.cues[1][0] == "Dos");
    }
    calls = 0;
    result = translate({{"A", "B"}, {"C"}}, {}, "Spanish", prompts, [&](const QString &, int) {
        ++calls;
        return calls == 1 ? QStringLiteral(R"({"1.1":"Uno","1.2":"","2":"Tres"})") : QString();
    }, [](int) {});
    CHECK(calls == 3 && result.retained == 1 && result.cues[0].join(" ") == "A B" && result.cues[1][0] == "Tres");
    return 0;
}
