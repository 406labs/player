#include "LineSearch.h"
#include "ProcessPriority.h"
#include "SimulatedHelper.h"
#include "TVmaze.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QScopeGuard>
#include <QSemaphore>
#include <QSettings>
#include <QTemporaryDir>
#include <cmath>
#include <limits>

using EpisodeText::Outcome;
using EpisodeText::Turn;

namespace {
QByteArray srt(const QList<std::pair<double, QString>> &lines, double length = 2) {
    QList<SubtitleCue> cues;
    for (const auto &[start, text] : lines) cues.append({start, start + length, text});
    return SubtitleTiming().renderSrt(cues);
}

bool ffmpeg(const QStringList &args) {
    QProcess process;
    process.setProcessChannelMode(QProcess::ForwardedChannels);
    process.start("ffmpeg", QStringList{"-nostdin", "-v", "error", "-y"} + args);
    return process.waitForFinished(60000) && process.exitStatus() == QProcess::NormalExit && !process.exitCode();
}

// For something that stays true once it is, as this can look at any time. The limit is only there for a hang. A shorter one
// is for what must not happen.
template<typename Condition>
bool until(Condition condition, int msecs = patience * 1000) {
    QElapsedTimer clock;
    clock.start();
    while (!condition()) {
        if (clock.elapsed() > msecs) return false;
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        QThread::msleep(2);
    }
    return true;
}

// The texts of the lines that match, with the first line's index.
QStringList matches(const QList<std::pair<double, QString>> &texts, const QString &query, bool approximate = false) {
    QList<LineMatch::Line> lines;
    for (const auto &[start, text] : texts) lines.append(LineMatch::line(start, start + 2, text));
    QStringList found;
    for (const auto &match : LineMatch::Query(query).find(LineMatch::Lines(lines).views()))
        if (match.approximate == approximate) found << QString::number(match.line) + (match.joined ? "+" : "");
    return found;
}

// Waits until nothing more can be found. A search works from the moment something changes, so this never comes too early.
bool settled(const LineSearch &search) { return until([&] { return !search.working(); }); }

// "S01E02 1.0 The words", or the name of an episode.
QStringList rows(const LineSearch &search) {
    QStringList result;
    for (int i = 0; i < search.count(); ++i) {
        const auto value = [&](LineSearch::Role role) { return search.data(search.index(i), role); };
        const double time = value(LineSearch::Time).toDouble();
        result << (time < 0 ? value(LineSearch::Name).toString()
            : search.code(value(LineSearch::Section).toString()) + " " + QString::number(time, 'f', 1) + " " + value(LineSearch::Spoken).toString());
    }
    return result;
}

// While one of these is there, a failed check also says what its search had, and the counts.
struct Values {
    const LineSearch &search;
    QList<std::pair<const char *, const std::atomic_int *>> counts;
    inline static const Values *current = nullptr;
    const Values *const outer = std::exchange(current, this);
    ~Values() { current = outer; }
    static void tell() {
        if (!current) return;
        const auto &search = current->search;
        auto out = qCritical();
        out << "Query" << search.query() << "summary" << search.summary() << "count" << search.count() << "rows" << rows(search).mid(0, 10)
            << "notes" << search.wordlessNote() << search.unreadNote() << search.awayNote()
            << "reading" << search.reading() << "working" << search.working() << "unread" << search.unread();
        for (const auto &[name, count] : current->counts) out << name << count->load();
    }
};
}

#undef CHECK
#define CHECK(test) do { if (!(test)) { qCritical("Failure at %d: %s", __LINE__, #test); Values::tell(); return 1; } } while (0)

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir dir;
    CHECK(dir.isValid());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.filePath("settings"));
    QCoreApplication::setOrganizationName("test");
    const auto root = QFileInfo(dir.path()).canonicalFilePath() + "/Lantern Quay";
    CHECK(QDir().mkpath(root));
    const auto path = [&](const QString &name) { return root + "/" + name; };

    // Finding lines.
    {
        const QList<std::pair<double, QString>> talk{{0, "The lighthouse keeper."}, {3, "It was the lighthouse,"}, {6, "all along, Señor Gómez."},
                                                     {20, "Where is the key?"}, {23, "Lighthouses need no key"}, {40, "for the door."}};
        CHECK(matches(talk, "LIGHTHOUSE was") == QStringList{"1"} && matches(talk, "gomez senor") == QStringList{"2"});
        CHECK(matches(talk, "keeper gomez").isEmpty() && matches(talk, "").isEmpty() && matches(talk, "?!").isEmpty());
        // The sentence goes on in the next subtitle.
        CHECK(matches(talk, "lighthouse all along") == QStringList{"1+"} && matches(talk, "along was") == QStringList{"1+"});
        // It doesn't after a full stop, or after a while.
        CHECK(matches(talk, "keeper was").isEmpty() && matches(talk, "need door").isEmpty() && matches(talk, "where need").isEmpty());
        // A line that has everything itself isn't shown again together with its neighbours.
        CHECK((matches({{0, "We take the key"}, {3, "and the key"}, {6, "and go"}}, "key") == QStringList{"0", "1"}));
        CHECK((matches({{0, "One and"}, {3, "two and"}, {6, "one"}}, "one two") == QStringList{"0+"}));
        // One typo in a longer word.
        CHECK(matches(talk, "lighthosue was").isEmpty() && matches(talk, "lighthosue was", true) == QStringList{"1"});
        CHECK(matches(talk, "lighthosue along", true) == QStringList{"1+"} && matches(talk, "kex", true).isEmpty());
        // Three dots lead to the next line, and so does a line that ends without anything.
        CHECK((matches({{0, "I thought..."}, {3, "you left"}}, "thought left") == QStringList{"0+"}));
        CHECK((matches({{0, "“I thought so.”"}, {3, "you left"}}, "thought left").isEmpty()));
        CHECK((matches({{0, "我以为"}, {3, "你走了。"}, {6, "再见"}}, "以为 走了") == QStringList{"0+"}));

        const auto marked = [](const QString &query, const QString &text) { return LineMatch::Query(query).marked(text); };
        CHECK(marked("key lighthouse", "The Lighthouse key!") == "The <b>Lighthouse</b> <b>key</b>!");
        CHECK(marked("senor", "¿Sen\u0303or & Señor?") == "¿<b>Sen\u0303or</b> &amp; <b>Señor</b>?");
        // The word itself, if it's there, rather than a part of another.
        CHECK(marked("key", "A monkey with a key") == "A monkey with a <b>key</b>" && marked("key", "A monkey") == "A mon<b>key</b>");
        CHECK(marked("lighthosue", "The lighthouse.") == "The <b>lighthouse</b>." && marked("x", "a < b") == "a &lt; b");
        CHECK(marked("국 走", "한국어 & 你走了") == "한<b>국</b>어 &amp; 你<b>走</b>了");
        CHECK(LineMatch::plain("{\\an8}<i>Tom &amp;\nJerry</i>") == "Tom & Jerry");
        CHECK(LineMatch::folded(" ¡Señor  Ibáñez-2, İzmir! 한국어 𝒳½ ") == "senor ibanez 2 izmir " + LineMatch::folded("한국어 𝒳½") && LineMatch::folded("한국어").size() > 3);
        CHECK(LineMatch::folded("♪ … ♪").isEmpty() && LineMatch::folded("A\u0301").size() == 1);
        // All lines of an episode share their memory, and come out as they went in.
        const auto one = LineMatch::line(1.5, 3.25, "¿Señor?"), two = LineMatch::line(5400.001, 5402, "你走了"), empty = LineMatch::line(6000, 6001, "");
        const LineMatch::Lines together({one, two, empty});
        for (int i = 0; i < 3; ++i) {
            const auto line = together.at(i), given = QList{one, two, empty}.at(i);
            const auto view = together.views().at(i);
            CHECK(line.start == given.start && line.end == given.end && line.text == given.text && line.folded == given.folded && line.open == given.open);
            CHECK(view.start == given.start && view.end == given.end && view.folded == given.folded && view.open == given.open);
        }
        CHECK(together.size() == 3 && LineMatch::Lines().isEmpty() && LineMatch::Lines().views().isEmpty());
    }

    // Reading a video and what lies next to it.
    const auto picture = QStringList{"-f", "lavfi", "-i", "color=red:size=64x36:rate=10:duration=12"};
    const auto english = dir.filePath("english.srt"), spanish = dir.filePath("spanish.srt");
    CHECK(writeFile(english, srt({{1, "Leave the key at the lighthouse."}, {5, "Nobody told Vera,"}, {7.5, "not even the harbour master."}})));
    CHECK(writeFile(spanish, srt({{1.2, "Deja la llave en el faro."}, {5.1, "Nadie avisó a Vera,"}, {9, "La llave."}})));
    const auto one = path("Lantern Quay S01E01 First Light.mkv"), two = path("Lantern Quay S01E02 Fog Signal.mp4"),
        three = path("Lantern Quay S01E03.mkv"), four = path("Lantern Quay S01E04.avi");
    CHECK(ffmpeg(picture + QStringList{"-i", english, "-i", spanish, "-map", "0", "-map", "1", "-map", "2", "-c:v", "mpeg4", "-c:s", "srt",
                                       "-metadata:s:s:0", "language=eng", "-metadata:s:s:1", "language=spa", one}));
    CHECK(ffmpeg(picture + QStringList{"-i", english, "-i", spanish, "-map", "0", "-map", "1", "-map", "2", "-c:v", "mpeg4", "-c:s", "mov_text",
                                       "-metadata:s:s:0", "language=eng", "-metadata:s:s:1", "language=spa", two}));
    CHECK(ffmpeg(picture + QStringList{"-c:v", "mpeg4", three}) && QFile::copy(three, four));
    const auto always = [] { return Turn::Go; };
    {
        for (const auto &video : {one, two}) {
            EpisodeText::Text text;
            const auto source = EpisodeText::look(video);
            // Through the index or with FFmpeg, it says how far it is.
            QList<double> parts;
            CHECK(!source.stamp.isEmpty() && EpisodeText::read(source, text, always, [&](double part) { parts.append(part); }) == Outcome::Read);
            CHECK(text.size() == 2 && !parts.isEmpty() && std::is_sorted(parts.cbegin(), parts.cend()) && parts.last() > .6 && parts.last() <= 1);
            CHECK(text[0].language == "eng" && text[1].language == "spa" && text[0].stream == 1 && text[0].lines.size() == 3);
            CHECK(std::abs(text[0].lines.at(2).start - 7.5) < .05 && std::abs(text[0].lines.at(2).end - 9.5) < .05);
            CHECK(text[0].lines.at(0).text == "Leave the key at the lighthouse." && text[1].lines.at(1).text == "Nadie avisó a Vera,");
            EpisodeText::Text none;
            CHECK(EpisodeText::read(source, none, [] { return Turn::Stop; }) == Outcome::Stopped);
        }
        // FFmpeg stands still while something else goes first.
        QElapsedTimer held;
        held.start();
        EpisodeText::Text later;
        CHECK(EpisodeText::read(EpisodeText::look(two), later, [&] { return held.elapsed() < 1500 ? Turn::Wait : Turn::Go; }) == Outcome::Read);
        CHECK(held.elapsed() >= 1500 && later.size() == 2);
        QProcess counting;
        counting.start("ffmpeg", {"-v", "error", "-re", "-f", "lavfi", "-i", "sine", "-f", "s16le", "pipe:1"});
        CHECK(counting.waitForReadyRead(patience * 1000) && ProcessPriority::hold(counting.processId(), true));
        while (counting.waitForReadyRead(500)) counting.readAll();
        CHECK(!counting.waitForReadyRead(700) && ProcessPriority::hold(counting.processId(), false) && counting.waitForReadyRead(patience * 1000));
        counting.kill();
        CHECK(counting.waitForFinished());
        // Files in other formats and encodings.
        const auto text = [&](const QString &name, const QByteArray &data) {
            const auto file = path("Lantern Quay S01E03" + name);
            EpisodeText::Text found;
            if (!writeFile(file, data) || EpisodeText::read(EpisodeText::look(three), found, always) != Outcome::Read) return QStringList{"failed"};
            QFile::remove(file);
            QStringList lines;
            for (const auto &track : std::as_const(found)) for (int i = 0; i < track.lines.size(); ++i) lines << QString::number(track.lines.at(i).start) + " " + track.lines.at(i).text;
            return lines;
        };
        CHECK(text(".srt", {}).isEmpty() && text(".srt", srt({{1, "Café"}})) == QStringList{"1 Café"});
        CHECK(text(".es.srt", "1\r\n00:00:01,000 --> 00:00:02,000\r\nCaf\xE9\r\n\r\n") == QStringList{"1 Café"});
        const QString wide = "1\n00:00:01,000 --> 00:00:02,000\nCafé\n\n";
        CHECK(text(".srt", QByteArray("\xFF\xFE", 2) + QByteArray(reinterpret_cast<const char *>(wide.utf16()), wide.size() * 2)) == QStringList{"1 Café"});
        CHECK(text(".vtt", "WEBVTT\n\n00:01.000 --> 00:02.000 align:start\n<v Vera>Hello\n\n") == QStringList{"1 Hello"});
        CHECK(text(".sub", "{25}{50}Hello|there\n{75}{90}you\n{100}{120}all\n").size() == 3 && text(".sup", "PG").isEmpty() && text(".idx", "# VobSub").isEmpty());
        // Drawings have no words, and a moving sign is one line.
        CHECK((text(".ass", "[Events]\nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
                            "Dialogue: 0,0:00:05.00,0:00:06.00,Main,,0,0,0,,{\\i1}Hello,\\Nthere{\\i0}\n"
                            "Comment: 0,0:00:05.00,0:00:06.00,Main,,0,0,0,,Not shown\n"
                            "Dialogue: 0,0:00:01.00,0:00:01.10,Sign,,0,0,0,,{\\pos(1,1)}Harbour\n"
                            "Dialogue: 0,0:00:01.10,0:00:01.20,Sign,,0,0,0,,{\\pos(2,1)}Harbour\n"
                            "Dialogue: 0,0:00:02.00,0:00:03.00,Sign,,0,0,0,,{\\an7\\p1}m 0 0 l 100 0 100 100\n"
                            "Dialogue: 0,0:00:09.00,0:00:10.00,Sign,,0,0,0,,Harbour\n") == QStringList{"1 Harbour", "5 Hello, there", "9 Harbour"}));
        EpisodeText::Text broken;
        CHECK(writeFile(path("Lantern Quay S01E09.mkv"), "nothing") && EpisodeText::read(EpisodeText::look(path("Lantern Quay S01E09.mkv")), broken, always) == Outcome::Failed);
        CHECK(QFile::remove(path("Lantern Quay S01E09.mkv")) && EpisodeText::look(path("Lantern Quay S01E09.mkv")).stamp.isEmpty());
    }

    // Saving the text.
    {
        const auto folder = dir.filePath("shelf");
        const auto saved = [&] { return QDir(folder).entryList(QDir::Files).size(); };
        EpisodeText::Shelf shelf(folder);
        const auto source = EpisodeText::look(one);
        EpisodeText::Text text;
        CHECK(EpisodeText::read(source, text, always) == Outcome::Read);
        // Only for folders in History.
        shelf.save(source, text);
        CHECK(!saved() && !shelf.load(source));
        shelf.keep({two});
        shelf.save(source, text);
        const auto back = shelf.load(source);
        CHECK(saved() == 1 && back && back->size() == 2 && back->at(1).key == text[1].key && back->at(1).language == "spa" && back->at(1).stream == 2);
        CHECK(back->at(0).lines.size() == 3 && back->at(0).lines.at(1).folded == "nobody told vera" && back->at(0).lines.at(1).open && back->at(0).lines.at(1).end == text[0].lines.at(1).end);
        // Another subtitle file, other contents or a corrected timing. The last one doesn't change the text.
        const auto extra = path("Lantern Quay S01E01 First Light.de.srt");
        CHECK(writeFile(extra, srt({{1, "Der Schlüssel."}})));
        const auto more = EpisodeText::look(one);
        CHECK(more.stamp != source.stamp && !shelf.load(more) && more.outside.size() == 1);
        CHECK(writeFile(extra, srt({{1, "Der andere Schlüssel."}})) && EpisodeText::look(one).stamp != more.stamp && QFile::remove(extra));
        auto record = PlaybackStore().load(one);
        SubtitleTiming timing;
        timing.offset = 1.5;
        record.setSubtitleTiming("embedded:2:subrip:named by playback", timing);
        CHECK(PlaybackStore().save(one, record));
        const auto corrected = EpisodeText::look(one);
        CHECK(corrected.stamp == source.stamp && corrected.timing(text[1]).offset == 1.5 && corrected.timing(text[0]).offset == 0);
        CHECK(PlaybackStore().save(one, PlaybackRecord()));
        // Without the drive, the folder's text is still there, by the names of its videos.
        const auto away = EpisodeText::away(one);
        CHECK(shelf.names(root) == QStringList(QFileInfo(one).fileName()) && shelf.names(root + "/").size() == 1 && shelf.names(folder).isEmpty());
        CHECK(shelf.load(away) && shelf.load(away)->at(0).key == text[0].key && !shelf.load(EpisodeText::away(two)));
        // Damaged files give nothing, or what was in them if only their name or the size they unpack to is wrong.
        const auto file = QDir(folder).filePath(QDir(folder).entryList(QDir::Files).first());
        QFile stored(file);
        CHECK(stored.open(QIODevice::ReadOnly));
        const auto whole = stored.readAll();
        stored.close();
        for (qsizetype at = 0; at < whole.size(); at += 3) {
            auto damaged = whole;
            damaged[at] = char(~damaged.at(at));
            CHECK(writeFile(file, damaged));
            const auto loaded = shelf.load(source);
            const auto start = 12 + source.stamp.size(), end = start + 2 + QFileInfo(one).fileName().toUtf8().size() + 4;
            CHECK(shelf.names(root).isEmpty() == (at < 12 || (at >= start && at < end - 4)));
            CHECK(!loaded || (at >= start && at < end && loaded->at(1).lines.at(2).text == text[1].lines.at(2).text));
            CHECK(writeFile(file, whole.first(at)) && !shelf.load(source));
        }
        CHECK(writeFile(file, whole) && shelf.load(source));
        // It goes with its video, and with the last video of its folder.
        const auto other = EpisodeText::look(two);
        shelf.save(other, text);
        CHECK(saved() == 2);
        shelf.keep({one, two});
        CHECK(saved() == 2);
        shelf.keep({two});
        CHECK(saved() == 1 && shelf.load(other) && !shelf.load(source));
        shelf.keep({"/elsewhere/Film.mkv"});
        CHECK(!saved());
        shelf.save(other, text);
        CHECK(!saved());
        // What an earlier start left behind goes as well.
        shelf.keep({two});
        shelf.save(other, text);
        EpisodeText::Shelf(folder).keep({two});
        CHECK(saved() == 1);
        EpisodeText::Shelf(folder).keep({});
        CHECK(!saved());
        // There's a limit, and what was used last stays.
        shelf.save(source, text);
        shelf.save(other, text);
        QFile older(QDir(folder).entryInfoList(QDir::Files, QDir::Time).last().filePath());
        for (const auto &entry : QDir(folder).entryInfoList(QDir::Files)) {
            QFile touched(entry.filePath());
            CHECK(touched.open(QIODevice::ReadWrite) && touched.setFileTime(QDateTime::currentDateTime().addSecs(-60), QFileDevice::FileModificationTime));
        }
        CHECK(shelf.load(source));
        EpisodeText::Shelf(folder, whole.size() * 3 / 2).trim();
        CHECK(saved() == 1 && shelf.load(source) && !shelf.load(other));
        // Without a folder, nothing is saved.
        EpisodeText::Shelf nowhere({});
        nowhere.keep({one});
        nowhere.save(source, text);
        nowhere.trim();
        CHECK(!nowhere.load(source));
    }

    // Searching a folder.
    const auto contains = [](const QString &name, const QString &query) { return name.contains(query.trimmed(), Qt::CaseInsensitive); };
    const auto names = [&](const QStringList &paths) {
        QStringList list;
        for (const auto &one : paths) list << QFileInfo(one).fileName();
        return list;
    };
    const auto all = names({one, two, three, four});
    LineSearch::Setup setup{dir.filePath("lines"), contains, TVmaze::parse};
    // Whether it looked at the files. A reading itself can start and end before this test sees it.
    std::atomic_int looks{0};
    setup.look = [&](const QString &video) { ++looks; return EpisodeText::look(video); };
    // A slow computer isn't a silent drive.
    setup.patience = std::numeric_limits<int>::max();
    {
        auto held = setup;
        std::atomic_bool wait{true};
        held.read = [&](const auto &source, auto &text, const auto &ask, const auto &progress) {
            while (wait && source.video == four && EpisodeText::goesOn(ask)) QThread::msleep(5);
            return EpisodeText::read(source, text, ask, progress);
        };
        LineSearch search(held);
        const Values values{search, {{"looks", &looks}}};
        search.setHistory({two});
        search.setEpisodes(root, all);
        CHECK(rows(search) == all && !search.searching() && search.summary().isEmpty() && search.row(2) == 2);
        search.setQuery("fog");
        CHECK(rows(search) == names({two}) && search.row(1) == 0 && search.row(0) == -1);
        // Nothing is read for a list that can't be seen.
        CHECK(settled(search) && !looks);
        search.setQuery({});
        search.setActive(true);
        search.setQuery("k");
        CHECK(settled(search) && !looks);
        search.setQuery("key lighthouse");
        CHECK(search.summary() == "Searching…" && until([&] { return search.summary() == "Reading 4 of 4…"; }) && search.wordlessNote().isEmpty());
        wait = false;
        CHECK(settled(search));
        CHECK((rows(search) == QStringList{"S01E01 1.0 Leave the key at the lighthouse.", "S01E02 1.0 Leave the key at the lighthouse."}));
        CHECK(search.summary() == "2 lines in 2 episodes" && search.data(search.index(0), LineSearch::Text) == "Leave the <b>key</b> at the <b>lighthouse</b>.");
        CHECK(search.wordless() == QStringList({three, four}) && search.wordlessNote() == "No text subtitles in S01E03 and S01E04" && search.unreadNote().isEmpty());
        CHECK(search.title(one) == "S01E01  First Light" && search.title(three) == "S01E03" && search.path(1) == two && search.code("Home video.mp4") == "Home video");
        // More words need no more reading.
        search.setQuery("vera");
        CHECK(settled(search) && looks == 4 && search.summary() == "2 lines in 2 episodes" && rows(search).first() == "S01E01 5.0 Nobody told Vera,");
        // A line in two languages is there once, in the one that is watched. Lines only one has are there too.
        search.setLanguage("es");
        CHECK(settled(search) && rows(search).first() == "S01E01 5.1 Nadie avisó a Vera," && search.count() == 2);
        search.setQuery("told harbour");
        CHECK(settled(search) && rows(search).first() == "S01E01 5.0 Nobody told Vera, not even the harbour master.");
        // A typo counts only if nothing else fits.
        search.setQuery("ligthhouse");
        CHECK(settled(search) && search.summary() == "2 lines in 2 episodes");
        search.setQuery("lave");
        CHECK(settled(search) && rows(search).join('|').contains("llave") && !rows(search).join('|').contains("Leave"));
        search.setQuery("nothing here");
        CHECK(settled(search) && !search.count() && search.summary() == "No lines found");

        // New subtitles, a corrected timing and a changed file count with the next look.
        CHECK(writeFile(path("Lantern Quay S01E03.srt"), srt({{2, "Vera has the harbour key."}})));
        auto record = PlaybackStore().load(one);
        SubtitleTiming timing;
        timing.offset = 2;
        record.setSubtitleTiming("embedded:2:subrip:spa", timing);
        CHECK(PlaybackStore().save(one, record));
        QFile changed(two);
        CHECK(changed.open(QIODevice::Append) && changed.write("more") == 4);
        changed.close();
        search.setQuery("vera");
        CHECK(settled(search) && search.summary() == "2 lines in 2 episodes");
        search.recheck();
        CHECK(settled(search));
        CHECK((rows(search) == QStringList{"S01E01 7.1 Nadie avisó a Vera,", "S01E01 5.0 Nobody told Vera,", "S01E02 5.1 Nadie avisó a Vera,", "S01E03 2.0 Vera has the harbour key."}) ||
              (rows(search) == QStringList{"S01E01 5.0 Nobody told Vera,", "S01E01 7.1 Nadie avisó a Vera,", "S01E02 5.1 Nadie avisó a Vera,", "S01E03 2.0 Vera has the harbour key."}));
        CHECK(search.wordless() == QStringList{four});
        CHECK(QFile::remove(path("Lantern Quay S01E03.srt")));
        search.recheck();
        CHECK(settled(search) && !rows(search).join('|').contains("S01E03"));
        // The same folder again keeps what is known. Another one forgets it.
        search.setEpisodes(root, names({one, two}));
        CHECK(settled(search) && search.count() == 3);
        search.setEpisodes(root + "/Other", {"Film.mkv"});
        CHECK(search.count() == 0 && settled(search) && search.count() == 0);
    }
    {
        // The next start finds the text that was saved, and doesn't read the videos again.
        auto counted = setup;
        std::atomic_int reads{0};
        counted.read = [&](const auto &source, auto &text, const auto &ask, const auto &) { ++reads; return EpisodeText::read(source, text, ask); };
        looks = 0;
        std::atomic_int removed{0}, reset{0};
        LineSearch search(counted);
        const Values values{search, {{"looks", &looks}, {"reads", &reads}, {"removed", &removed}, {"reset", &reset}}};
        search.setHistory({two});
        search.setEpisodes(root, names({one, two}));
        search.setActive(true);
        search.setQuery("vera");
        CHECK(until([&] { return search.count() > 0; }) && settled(search) && !reads);
        // Rows that stay aren't replaced when more come in.
        QObject::connect(&search, &QAbstractItemModel::rowsRemoved, [&] { ++removed; });
        QObject::connect(&search, &QAbstractItemModel::modelReset, [&] { ++reset; });
        search.recheck();
        CHECK(settled(search) && looks == 4 && !removed && !reset);
        // More important work leaves it a little now and then, or nothing.
        search.setHistory({});
        CHECK(QDir(dir.filePath("lines")).entryList(QDir::Files).isEmpty());
    }
    {
        auto patient = setup;
        std::atomic<LineSearch::Pace> pace{LineSearch::Pace::Wait};
        patient.folder.clear();
        patient.pace = [&] { return pace.load(); };
        std::atomic_int reads{0}, takes{100}, most{1}, begun{0}, hurried{0};
        QElapsedTimer clock;
        qint64 took = 0;
        patient.read = [&](const auto &, auto &, const auto &ask, const auto &) {
            // It rests ten times as long as it read, but not longer than 15 seconds.
            if (reads && pace == LineSearch::Pace::Rest && clock.elapsed() < std::min<qint64>(10 * took, 15000)) ++hurried;
            ++begun;
            while (reads >= most && EpisodeText::goesOn(ask)) QThread::msleep(5);
            clock.start();
            QThread::msleep(takes);
            took = clock.restart();
            ++reads;
            return EpisodeText::goesOn(ask) ? Outcome::Read : Outcome::Stopped;
        };
        LineSearch search(patient);
        const Values values{search, {{"reads", &reads}, {"begun", &begun}, {"hurried", &hurried}}};
        search.setEpisodes(root, all);
        search.setActive(true);
        search.setQuery("vera");
        CHECK(until([&] { return search.reading(); }) && !until([&] { return begun > 0; }, 700) && search.reading());
        pace = LineSearch::Pace::Rest;
        CHECK(until([&] { return begun == 2 && search.summary() == "Reading 2 of 4…"; }) && !hurried);
        most = 4;
        pace = LineSearch::Pace::Free;
        CHECK(settled(search) && reads == 4);
        // Files that are read at once needn't wait long for each other.
        takes = reads = 0;
        pace = LineSearch::Pace::Rest;
        {
            LineSearch search(patient);
            const Values values{search, {{"reads", &reads}}};
            search.setEpisodes(root, all);
            search.setActive(true);
            search.setQuery("vera");
            CHECK(settled(search) && reads == 4);
        }
        // Emptying the field stops it.
        search.setQuery({});
        pace = LineSearch::Pace::Wait;
        search.setQuery("vera");
        CHECK(until([&] { return search.reading(); }));
        search.setQuery({});
        CHECK(!search.reading());
    }
    {
        // One that takes long shows that it goes on, and ends as soon as nobody waits for it.
        auto slow = setup;
        slow.folder.clear();
        std::atomic_int reads{0}, ended{0};
        std::atomic_bool further{false};
        slow.read = [&](const auto &, auto &, const auto &ask, const auto &progress) {
            ++reads;
            while (EpisodeText::goesOn(ask)) {
                if (further) progress(.42);
                QThread::msleep(5);
            }
            ++ended;
            return Outcome::Stopped;
        };
        LineSearch search(slow);
        const Values values{search, {{"reads", &reads}, {"ended", &ended}}};
        search.setEpisodes(root, all);
        search.setActive(true);
        search.setQuery("vera");
        CHECK(until([&] { return search.summary() == "Reading 1 of 4…"; }));
        further = true;
        CHECK(until([&] { return search.summary() == "Reading 1 of 4… 42%"; }));
        search.setActive(false);
        CHECK(!search.reading() && until([&] { return ended == 1; }) && reads == 1);
    }
    {
        // All shows of History, where reading waits for a longer word, a pause and an unsuccessful look at the names.
        const auto distant = root + "/Far away";
        CHECK(QDir().mkpath(distant));
        const auto old = distant + "/Old Harbour 2.mkv", older = distant + "/Old Harbour 10.mkv";
        CHECK(QFile::copy(one, old) && QFile::copy(two, older));
        auto wide = setup;
        wide.folder = dir.filePath("wide");
        wide.matches = {};
        wide.eager = false;
        wide.settling = 400;
        wide.perShow = 2;
        std::atomic_int reads{0}, waited{-1};
        wide.read = [&](const auto &source, auto &text, const auto &ask, const auto &progress) { ++reads; return EpisodeText::read(source, text, ask, progress); };
        const auto card = [](const QString &folder, const QStringList &files, bool audio = false, const QString &place = {}) {
            return QVariantMap{{"folder", folder}, {"filenames", files}, {"audio", audio}, {"place", place}, {"drive", place.isEmpty() ? QString() : "Blue"}};
        };
        const QStringList distantNames{"Old Harbour 2.mkv", "Old Harbour 10.mkv"};
        const QVariantList cards{card(root, names(all)), card(root, {"Song.mp3"}, true), card(distant, distantNames)};
        const auto group = [](const LineSearch &search, int index) { return search.groups().value(index).toMap(); };
        {
            LineSearch search(wide);
            const Values values{search, {{"reads", &reads}, {"waited", &waited}}};
            search.setHistory({one, two, old});
            search.setCards(cards);
            search.setActive(true);
            // Two letters aren't enough to read files, whatever the names say.
            search.setMayRead(true);
            search.setQuery("ke");
            CHECK(settled(search) && search.unread() == 6 && !until([&] { return reads > 0; }, 700) && !search.reading() && search.groups().isEmpty());
            // Something has that name.
            search.setMayRead(false);
            search.setQuery("key");
            search.setQuery("lighthouse");
            CHECK(!until([&] { return reads > 0; }, 700) && search.unread() == 6);
            // Nothing has, but the words still change, so it waits for a pause after the last change.
            QElapsedTimer pause;
            QObject::connect(&search, &LineSearch::changed, [&] { if (waited < 0 && search.reading()) waited = int(pause.elapsed()); });
            for (const auto &text : {"lla", "llav", "llave"}) {
                pause.start();
                search.setQuery(text);
                search.setMayRead(true);
                until([&] { return reads > 0; }, 200);
            }
            CHECK(settled(search) && !search.unread() && reads == 6 && waited >= 300);
            CHECK(search.groups().size() == 2 && group(search, 0)["folder"] == root && group(search, 0)["total"] == 4 && group(search, 0)["more"] == 2);
            CHECK(group(search, 0)["lines"].toList().size() == 2 && group(search, 1)["folder"] == distant && group(search, 1)["total"] == 4);
            const auto line = group(search, 0)["lines"].toList().at(1).toMap();
            CHECK(line["path"] == one && !line["first"].toBool() && line["spoken"] == "La llave." && line["line"] == "La <b>llave</b>.");
            CHECK(group(search, 0)["wordless"].toStringList() == QStringList({three, four}) && group(search, 1)["wordlessNote"].toString().isEmpty());
            // The number of an episode only says enough next to its show.
            CHECK(group(search, 0)["wordlessNote"] == "No text subtitles in S01E03 and S01E04" && search.wordlessNote() == "No text subtitles in 2 episodes");
            search.showMore(root);
            CHECK(group(search, 0)["more"] == 0 && group(search, 0)["lines"].toList().size() == 4 && group(search, 1)["more"] == 2);
            CHECK(search.summary() == "8 lines in 4 episodes" && search.awayNote().isEmpty());
        }
        {
            // The next time, what was saved is searched at once, even if there's a name like that.
            reads = 0;
            LineSearch search(wide);
            const Values values{search, {{"reads", &reads}}};
            search.setHistory({one, two, old});
            search.setCards(cards);
            search.setActive(true);
            search.setQuery("llave");
            CHECK(until([&] { return !search.groups().isEmpty(); }) && settled(search) && !reads && search.groups().size() == 2 && !search.unread());
        }
        {
            // Without their drive, episodes have the text they had. One that was never read has none.
            auto away = cards;
            away[2] = card(distant, {}, false, "disconnected");
            away.append(card(root + "/Never read", {}, false, "disconnected"));
            LineSearch search(wide);
            const Values values{search, {{"reads", &reads}}};
            search.setHistory({one, two, old});
            search.setCards(away);
            search.setActive(true);
            CHECK(search.awayNote().isEmpty());
            search.setQuery("llave");
            CHECK(until([&] { return search.groups().size() == 2; }) && settled(search));
            CHECK(group(search, 1)["away"].toBool() && group(search, 1)["drive"] == "Blue");
            CHECK(group(search, 1)["total"] == 4 && search.path(4) == old && search.path(5) == older && !search.unread());
            CHECK(search.awayNote() == "Not searched: 1 show on “Blue”");
        }
        {
            // Typing on until a name fits stops it.
            wide.folder.clear();
            std::atomic_bool wait{true};
            wide.read = [&](const auto &, auto &, const auto &ask, const auto &) {
                ++reads;
                while (wait && EpisodeText::goesOn(ask)) QThread::msleep(5);
                return ask() == Turn::Stop ? Outcome::Stopped : Outcome::Read;
            };
            reads = 0;
            LineSearch search(wide);
            const Values values{search, {{"reads", &reads}}};
            search.setCards(cards);
            search.setActive(true);
            search.setMayRead(true);
            // Two characters are a word in Chinese or Japanese.
            search.setQuery("灯台");
            CHECK(until([&] { return reads == 1; }) && search.reading());
            search.setMayRead(false);
            CHECK(!search.reading() && search.unread() == 6 && !until([&] { return reads > 1; }, 600));
            // Asking for it counts until the words are gone.
            search.readAll();
            CHECK(until([&] { return reads == 2; }) && search.reading());
            search.setQuery("灯台守");
            CHECK(search.reading());
            search.setQuery({});
            CHECK(!search.reading());
            wait = false;
            search.setQuery("灯台");
            CHECK(until([&] { return search.unread() == 6; }) && settled(search) && !until([&] { return reads > 2; }, 600));
        }
        CHECK(QDir(distant).removeRecursively());
    }
    {
        // A drive that doesn't answer for one file, and then for none.
        auto silent = setup;
        silent.folder.clear();
        silent.patience = 300;
        QSemaphore answer;
        std::atomic_int asked{0};
        std::atomic_bool everything{false}, answers{false};
        // Each reading has a copy of this until it has ended.
        const auto copies = std::make_shared<int>();
        // The looks that the search no longer waits for.
        int givenUp = 0;
        silent.look = [&, copies](const QString &video) {
            if (!answers && (everything || video == two)) { ++asked; answer.acquire(); }
            return EpisodeText::look(video);
        };
        LineSearch search(silent);
        const Values values{search, {{"asked", &asked}}};
        const auto allEnded = [&, idle = copies.use_count()] { return until([&] { return copies.use_count() == idle; }); };
        // Quitting ends Player even then, but this waits for its threads.
        const auto leave = qScopeGuard([&] { answers = true; answer.release(1000); });
        // On a slow computer, any file can take longer than these 300 ms. So the search's timers stand still while it reads, unless
        // the drive holds it up.
        struct Still : QObject {
            std::function<bool()> reads;
            bool eventFilter(QObject *, QEvent *event) override { return event->type() == QEvent::Timer && reads(); }
        } still;
        QObject::connect(&search, &LineSearch::changed, [&] { if (!search.reading()) givenUp = asked; });
        still.reads = [&] { return search.reading() && asked == givenUp; };
        app.installEventFilter(&still);
        search.setEpisodes(root, all);
        search.setActive(true);
        search.setQuery("vera");
        CHECK(settled(search));
        CHECK(search.summary() == "1 line in 1 episode" || search.summary() == "2 lines in 1 episode");
        CHECK(search.unreadNote() == "The drive didn’t answer for S01E02" && asked == 1);
        answer.release();
        CHECK(allEnded());
        everything = true;
        search.recheck();
        CHECK(settled(search));
        CHECK(search.unreadNote() == "The drive didn’t answer for 4 episodes" && asked <= 4);
        // Player doesn't ask it more and more often.
        const int before = asked;
        search.recheck();
        CHECK(settled(search) && asked == before);
        answers = true;
        answer.release(100);
        // It answers again, and the next look reads what was left.
        CHECK(allEnded());
        search.recheck();
        CHECK(settled(search));
        CHECK(search.unreadNote().isEmpty() && search.summary() == "3 lines in 2 episodes");
    }
    {
        // As many lines as fit, and all of them counted.
        QList<std::pair<double, QString>> many;
        for (int i = 0; i < 900; ++i) many.append({i * 3., QString("Number %1 again").arg(i)});
        CHECK(writeFile(path("Lantern Quay S01E04.srt"), srt(many)));
        LineSearch search(setup);
        const Values values{search, {}};
        search.setEpisodes(root, names({four}));
        search.setActive(true);
        search.setQuery("number again");
        CHECK(settled(search));
        CHECK(search.count() == 300 && search.summary() == "900 lines in 1 episode");
        // Rows that stay show the new words in bold.
        int renewed = 0;
        QObject::connect(&search, &QAbstractItemModel::dataChanged, [&] { ++renewed; });
        const auto shown = [&] { return search.data(search.index(7), LineSearch::Text).toString(); };
        CHECK(shown() == "<b>Number</b> 7 <b>again</b>");
        search.setQuery("again");
        CHECK(shown() == "<b>Number</b> 7 <b>again</b>" && settled(search) && shown() == "Number 7 <b>again</b>" && renewed == 1);
        // Songs have no lines.
        search.setEpisodes(root, {"Song.mp3"});
        CHECK(!search.hasVideos() && !search.searching() && search.summary().isEmpty());
    }
    {
        // Subtitles that Player made of a video in two languages, and the ones where the scenes in the other one are translated.
        const auto make = [&](const QString &id, const QByteArray &text) {
            GeneratedSubtitle track;
            track.id = id;
            track.source = GeneratedSubtitle::fingerprint(three, {});
            track.language = "en";
            track.path = track.cache = QFileInfo(dir.path()).canonicalFilePath() + "/" + id + ".srt";
            track.sha = QCryptographicHash::hash(text, QCryptographicHash::Sha256);
            return track;
        };
        const auto both = srt({{1, "Is the boat ready?"}, {4, "El barco sale mañana."}, {8, "Then we wait."}});
        const auto translated = srt({{1, "Is the boat ready?"}, {4, "The boat leaves tomorrow."}, {8, "Then we wait."}});
        auto mixed = make("mixed", both), english = make("english", translated);
        mixed.others = {"es"};
        mixed.parts = {{3500, 7000, "es"}};
        english.translatedFrom = "es";
        CHECK(writeFile(mixed.path, both) && writeFile(english.path, translated));
        PlaybackRecord record;
        record.rememberGenerated(mixed);
        CHECK(PlaybackStore().save(three, record));
        LineSearch search(setup);
        const Values values{search, {}};
        search.setEpisodes(root, names({three}));
        search.setActive(true);
        search.setLanguage("en");
        search.setQuery("boat");
        CHECK(settled(search) && rows(search) == QStringList{"S01E03 1.0 Is the boat ready?"});
        search.setQuery("barco manana");
        CHECK(settled(search) && rows(search) == QStringList{"S01E03 4.0 El barco sale mañana."});
        // With the translation, each line is there once, and its words are found in both languages.
        record.rememberGenerated(english);
        CHECK(PlaybackStore().save(three, record));
        search.recheck();
        CHECK(settled(search) && rows(search) == QStringList{"S01E03 4.0 El barco sale mañana."});
        search.setQuery("boat");
        CHECK(settled(search) && rows(search) == QStringList({"S01E03 1.0 Is the boat ready?", "S01E03 4.0 The boat leaves tomorrow."}));
        CHECK(PlaybackStore().save(three, {}));
    }
    return 0;
}
