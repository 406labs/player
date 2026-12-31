#include "LineSearch.h"
#include "MediaTypes.h"
#include "TranscriptionLanguage.h"
#include <QDir>
#include <QElapsedTimer>
#include <QThread>
#include <atomic>

using EpisodeText::Outcome;
using EpisodeText::Source;
using EpisodeText::Turn;

// More lines than anyone would look through. Another word helps then.
constexpr int mostRows = 300;
// The same line in another language starts at nearly the same moment.
constexpr double sameMoment = 1.5;
// Threads that may be stuck before Player gives a silent drive up.
constexpr int mostStuck = 2;
// Milliseconds with the same file until it's worth saying how far it is.
constexpr int longRead = 2000;

// One pass over the files, in a thread of its own. It only uses what is in here, so nobody has to wait for it.
struct LineSearch::Session {
    LineSearch *owner;
    decltype(Setup::look) look;
    decltype(Setup::read) read;
    std::shared_ptr<EpisodeText::Shelf> shelf;
    QList<int> episodes;
    QStringList files;
    QList<QByteArray> known;
    QList<bool> away;
    // Whether it reads the files whose text isn't saved, or only finds out which they are.
    bool reads = true;
    std::atomic_bool stopped{false};
    std::atomic<Pace> pace{Pace::Free};
    // What it's working on, and since when it hasn't heard from the drive.
    std::atomic_int episode{-1};
    std::atomic<qint64> heard{0};
    // How much of that file is read, and since when.
    std::atomic<double> part{0};
    std::atomic<qint64> began{0};
    QElapsedTimer clock;
    std::atomic_bool running{false};
    // Only for the owner: its drive hasn't answered for too long.
    bool silent = false;

    void hear() { heard = clock.elapsed(); }
    Turn ask() {
        hear();
        return stopped ? Turn::Stop : pace == Pace::Wait ? Turn::Wait : Turn::Go;
    }
    bool goesOn() { return EpisodeText::goesOn([this] { return ask(); }); }
};

// Looks through the text in a thread of its own. Hundreds of episodes take long enough to hold up the picture.
struct LineSearch::Question {
    struct Part {
        int episode, revision;
        EpisodeText::Text text;
        QList<SubtitleTiming> timings;
        QList<Row> rows;
    };
    LineSearch *owner;
    LineMatch::Query query;
    QString preferred;
    bool typos;
    QList<Part> parts;
    std::atomic_bool stopped{false};
};

LineSearch::LineSearch(Setup given) : setup(std::move(given)), shelf(std::make_shared<EpisodeText::Shelf>(setup.folder)) {
    threads.setMaxThreadCount(1);
    threads.setThreadPriority(QThread::LowPriority);
    finder.setMaxThreadCount(1);
    typing.setSingleShot(true);
    typing.setInterval(300);
    connect(&typing, &QTimer::timeout, this, &LineSearch::start);
    settling.setSingleShot(true);
    settling.setInterval(setup.settling);
    connect(&settling, &QTimer::timeout, this, &LineSearch::permit);
    watching.setInterval(200);
    connect(&watching, &QTimer::timeout, this, &LineSearch::watch);
    arriving.setSingleShot(true);
    arriving.setInterval(50);
    connect(&arriving, &QTimer::timeout, this, &LineSearch::update);
    leaving.setSingleShot(true);
    leaving.setInterval(60000);
    // What is saved is back quickly.
    connect(&leaving, &QTimer::timeout, this, [this] {
        forgetAnswers();
        for (auto &video : videos) {
            const Video fresh;
            video.state = fresh.state;
            video.stamp.clear();
            video.text.clear();
            video.timings.clear();
        }
    });
}

LineSearch::~LineSearch() {
    stop();
    forgetAnswers();
    finder.waitForDone();
    threads.waitForDone();
}

QVariant LineSearch::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() >= rows.size()) return {};
    const auto &row = rows.at(index.row());
    const auto &name = videos.at(row.episode).name;
    switch (role) {
    case Name: return name;
    case Episode: return row.episode;
    case Time: return row.time;
    case Text: return marks.marked(row.text);
    case Spoken: return row.text;
    case Section: return row.time < 0 ? QString() : name;
    }
    return {};
}

QHash<int, QByteArray> LineSearch::roleNames() const {
    return {{Name, "name"}, {Episode, "episode"}, {Time, "time"}, {Text, "line"}, {Spoken, "spoken"}, {Section, "section"}};
}

void LineSearch::setShows(QList<Show> given) {
    for (auto &show : given) {
        if (!show.names.isEmpty()) continue;
        if (show.away) show.names = shelf->names(show.folder);
        else for (const auto &old : std::as_const(shows)) if (old.folder == show.folder && !old.away) show.names = old.names;
    }
    if (given == shows) return;
    stop();
    forgetAnswers();
    QHash<QString, Video> known;
    for (auto &video : videos) known.insert(video.path, std::move(video));
    beginResetModel();
    shows = given;
    rows.clear();
    found = foundIn = 0;
    totals.clear();
    videos.clear();
    for (int i = 0; i < shows.size(); ++i) {
        const auto &show = std::as_const(shows).at(i);
        for (const auto &name : show.names) {
            const auto path = QDir(show.folder).filePath(name);
            auto video = known.value(path);
            // Its text may be from before the drive went away or came back.
            if (video.away != show.away) video = {};
            video.name = name;
            video.path = path;
            video.show = i;
            video.away = show.away;
            video.audio = audioSuffixes().contains(QFileInfo(name).suffix().toLower());
            videos.append(video);
        }
    }
    endResetModel();
    matchNames();
    recheck();
    update();
}

void LineSearch::setCards(const QVariantList &cards) {
    QList<Show> given;
    for (const auto &entry : cards) {
        const auto card = entry.toMap();
        if (card["audio"].toBool()) continue;
        given.append({card["folder"].toString(), card["filenames"].toStringList(), card["place"] == "disconnected", card["drive"].toString()});
    }
    setShows(given);
}

void LineSearch::setLanguage(const QString &language) {
    const auto tag = TranscriptionLanguage::tag(language);
    if (preferred == tag) return;
    preferred = tag;
    forgetAnswers();
    if (searching()) update();
}

void LineSearch::setHistory(const QStringList &list) { shelf->keep(list); }

void LineSearch::recheck() {
    stale = true;
    if (active && searching()) typing.start();
}

bool LineSearch::searching() const {
    return hasVideos() && LineMatch::folded(words).remove(' ').size() >= 2;
}

bool LineSearch::hasVideos() const {
    return std::any_of(videos.cbegin(), videos.cend(), [](const Video &video) { return !video.audio; });
}

void LineSearch::setQuery(const QString &text) {
    if (words == text) return;
    const bool before = searching();
    words = text;
    opened.clear();
    matchNames();
    forgetAnswers();
    if (!searching()) {
        typing.stop();
        stop();
        stale = true;
        asked = false;
    } else if (active && (!before || stale)) typing.start();
    settling.start();
    permit();
    update();
    emit queryChanged();
}

void LineSearch::setActive(bool value) {
    if (active == value) return;
    active = value;
    if (active) {
        leaving.stop();
        // The answers may have gone with the text.
        recheck();
        update();
    } else {
        leaving.start();
        typing.stop();
        asked = false;
        stop();
    }
    emit activeChanged();
}

void LineSearch::start() {
    if (!stale || !active || !searching()) return;
    stop();
    stale = false;
    QList<int> all;
    for (int i = 0; i < videos.size(); ++i) if (!videos.at(i).audio) all.append(i);
    begin(all, setup.eager);
}

bool LineSearch::longEnough() const {
    // Two characters can be a word in Chinese or Japanese, and four letters are most of one in English. UTF-8 needs more
    // room for a character that says more.
    return LineMatch::folded(words).remove(' ').normalized(QString::NormalizationForm_C).toUtf8().size() >= 4;
}

void LineSearch::setMayRead(bool value) {
    if (allowed == value) return;
    allowed = value;
    permit();
    emit changed();
}

void LineSearch::readAll() {
    asked = true;
    permit();
}

void LineSearch::permit() {
    if (setup.eager) return;
    const bool may = mayGoOn();
    if (session && session->reads && !may) {
        for (const int episode : indexes(State::Waiting)) {
            videos[episode].state = State::Unread;
            videos[episode].pending = false;
        }
        stop();
    } else if (may && (asked || !settling.isActive()) && !session && !stale) {
        if (const auto unread = indexes(State::Unread); !unread.isEmpty()) begin(unread, true);
    }
}

void LineSearch::showMore(const QString &folder) {
    opened.insert(folder);
    show();
    emit changed();
}

void LineSearch::begin(const QList<int> &episodes, bool reads) {
    if (episodes.isEmpty() || stuck >= mostStuck) {
        for (const int episode : episodes) videos[episode].state = State::Silent;
        finish();
        return;
    }
    session = std::make_shared<Session>();
    session->owner = this;
    session->look = setup.look;
    session->read = setup.read;
    session->shelf = shelf;
    session->episodes = episodes;
    for (const int episode : episodes) {
        videos[episode].pending = true;
        session->files << path(episode);
        session->known << videos.at(episode).stamp;
        session->away << videos.at(episode).away;
    }
    session->reads = reads;
    session->pace = setup.pace();
    session->clock.start();
    percent = 0;
    sessions.append(session);
    threads.start([session = session] { work(session); });
    watching.start();
    emit changed();
}

void LineSearch::work(const std::shared_ptr<Session> &session) {
    const auto tell = [&](int episode, const Source &source, const std::optional<EpisodeText::Text> &text, State state) {
        QMetaObject::invokeMethod(session->owner, [session, episode, source, text, state] {
            if (session->owner->session == session) session->owner->receive(episode, source, text, state);
        });
    };
    session->hear();
    session->running = true;
    // What is known already comes first.
    QList<std::pair<int, Source>> unread;
    for (int i = 0; i < session->files.size() && session->goesOn(); ++i) {
        const int episode = session->episodes.at(i);
        session->episode = episode;
        const auto source = session->away.at(i) ? EpisodeText::away(session->files.at(i)) : session->look(session->files.at(i));
        if (source.stamp.isEmpty()) tell(episode, source, {}, State::Missing);
        else if (source.stamp == session->known.at(i)) tell(episode, source, {}, State::Read);
        else if (const auto text = session->shelf->load(source)) tell(episode, source, text, State::Read);
        else if (session->away.at(i)) tell(episode, source, {}, State::Missing);
        else if (!session->reads) tell(episode, source, {}, State::Unread);
        else {
            tell(episode, source, {}, State::Waiting);
            unread.append({episode, source});
        }
    }
    for (const auto &[episode, source] : std::as_const(unread)) {
        if (!session->goesOn()) break;
        session->episode = episode;
        QElapsedTimer clock;
        clock.start();
        session->part = 0;
        session->began = session->clock.elapsed();
        EpisodeText::Text text;
        const auto outcome = session->read(source, text, [&] { return session->ask(); }, [&](double part) { session->part = part; });
        session->part = 0;
        if (outcome == Outcome::Stopped) break;
        if (outcome == Outcome::Read) session->shelf->save(source, text);
        tell(episode, source, outcome == Outcome::Read ? std::optional(text) : std::nullopt,
             outcome == Outcome::Read ? State::Read : outcome == Outcome::Silent ? State::Silent : State::Broken);
        // Something more important runs, so most of the time goes to that.
        QElapsedTimer rest;
        rest.start();
        const auto pause = std::min<qint64>(10 * clock.elapsed(), 15000);
        while (session->pace == Pace::Rest && rest.elapsed() < pause && session->goesOn()) QThread::msleep(50);
    }
    if (!unread.isEmpty()) session->shelf->trim();
    QMetaObject::invokeMethod(session->owner, [session] { session->owner->ended(session); });
}

void LineSearch::ended(const std::shared_ptr<Session> &one) {
    sessions.removeOne(one);
    if (one->silent) threads.setMaxThreadCount(1 + --stuck);
    if (session == one) finish();
}

void LineSearch::stop() {
    if (!session) return;
    session->stopped = true;
    session.reset();
    watching.stop();
    emit changed();
}

void LineSearch::watch() {
    if (!session) return;
    session->pace = setup.pace();
    // One that was stopped can be stuck too, and the next one shouldn't have to wait for it.
    for (const auto &one : std::as_const(sessions)) {
        if (one->silent || !one->running || one->clock.elapsed() - one->heard < setup.patience) continue;
        one->silent = true;
        threads.setMaxThreadCount(1 + ++stuck);
    }
    const int now = session->clock.elapsed() - session->began < longRead ? 0 : int(session->part * 100);
    if (percent != now) {
        percent = now;
        emit changed();
    }
    if (!session->silent) return;
    // The other files are probably on the same drive, but it can also be a single one that can't be read.
    const int silent = session->episode;
    const auto episodes = session->episodes;
    const bool reads = session->reads;
    stop();
    QList<int> left;
    for (const int episode : episodes) {
        if (episode == silent) videos[episode].state = State::Silent;
        else if (videos.at(episode).pending) left.append(episode);
    }
    begin(left, reads);
    update();
}

void LineSearch::receive(int episode, const Source &source, const std::optional<EpisodeText::Text> &text, State state) {
    auto &video = videos[episode];
    if (text) video.text = *text;
    // Its lines are from other files than the ones that are there now.
    else if (state != State::Read) video.text.clear();
    QList<SubtitleTiming> timings;
    for (const auto &track : std::as_const(video.text)) timings.append(source.timing(track));
    if (state != State::Read || source.stamp != video.stamp || timings != video.timings) {
        ++video.revision;
        video.exact.reset();
        video.similar.reset();
    }
    video.stamp = state == State::Read ? source.stamp : QByteArray();
    video.timings = timings;
    video.state = state == State::Read && video.text.isEmpty() ? State::Wordless : state;
    video.pending = state == State::Waiting;
    if (!arriving.isActive()) arriving.start();
}

void LineSearch::finish() {
    session.reset();
    watching.stop();
    update();
    permit();
}

QList<LineSearch::Row> LineSearch::find(int episode, const EpisodeText::Text &text, const QList<SubtitleTiming> &timings, const Question &question) {
    QList<qsizetype> order;
    for (qsizetype i = 0; i < text.size(); ++i) order.append(i);
    std::stable_partition(order.begin(), order.end(), [&](qsizetype i) {
        return !question.preferred.isEmpty() && TranscriptionLanguage::tag(text.at(i).language) == question.preferred;
    });
    QList<Row> result;
    for (const auto index : std::as_const(order)) {
        const auto &track = text.at(index);
        const auto &timing = timings.at(index);
        const auto others = result.size();
        for (const auto &match : question.query.find(track.lines.views(), question.typos)) {
            const auto line = track.lines.at(match.line);
            const double time = std::max(0., timing.videoTime(line.start, line.start));
            if (std::any_of(result.cbegin(), result.cbegin() + others, [&](const Row &row) { return std::abs(row.time - time) < sameMoment; })) continue;
            result.append({episode, time, match.joined ? line.text + " " + track.lines.at(match.line + 1).text : line.text});
        }
    }
    std::stable_sort(result.begin(), result.end(), [](const Row &a, const Row &b) { return a.time < b.time; });
    return result;
}

void LineSearch::matchNames() {
    named.clear();
    if (!setup.matches) return;
    for (int i = 0; i < videos.size(); ++i)
        if (setup.matches(videos.at(i).name, words)) named.append(i);
}

void LineSearch::forgetAnswers() {
    if (question) question->stopped = true;
    question.reset();
    answered = false;
    for (auto &video : videos) {
        video.exact.reset();
        video.similar.reset();
    }
}

void LineSearch::update() {
    arriving.stop();
    if (searching()) ask();
    show();
    emit changed();
}

void LineSearch::ask() {
    // More text can come in meanwhile. The answer asks again.
    if (question) return;
    // Words with a typo only count if nothing else fits.
    for (const bool typos : {false, true}) {
        const auto answer = typos ? &Video::similar : &Video::exact;
        QList<Question::Part> parts;
        bool any = false;
        for (int i = 0; i < videos.size(); ++i) {
            const auto &video = videos.at(i);
            if (!(video.*answer)) parts.append({i, video.revision, video.text, video.timings, {}});
            else any |= !(video.*answer)->isEmpty();
        }
        if (parts.isEmpty()) {
            if (any) return;
            continue;
        }
        question.reset(new Question{this, LineMatch::Query(words), preferred, typos, std::move(parts)});
        finder.start([question = question] {
            for (auto &part : question->parts) {
                if (question->stopped) return;
                part.rows = find(part.episode, part.text, part.timings, *question);
            }
            QMetaObject::invokeMethod(question->owner, [question] {
                auto &search = *question->owner;
                if (search.question != question) return;
                search.question.reset();
                search.answered = true;
                for (const auto &part : std::as_const(question->parts)) {
                    auto &video = search.videos[part.episode];
                    // It was read again meanwhile, so this is about lines that may be gone.
                    if (video.revision != part.revision) continue;
                    (question->typos ? video.similar : video.exact) = part.rows;
                }
                search.update();
            });
        });
        return;
    }
}

void LineSearch::show() {
    QList<Row> now;
    for (const int episode : std::as_const(named)) now.append({episode, -1, {}});
    // The lines for what was typed before stay for the moment it takes to find the new ones.
    const bool waits = searching() && !answered;
    if (waits) {
        for (const auto &row : std::as_const(rows)) if (row.time >= 0) now.append(row);
    } else {
        found = foundIn = 0;
        totals = QList<int>(shows.size(), 0);
        for (const auto answer : {&Video::exact, &Video::similar}) {
            if (!searching() || found) break;
            for (const auto &video : std::as_const(videos)) {
                const auto here = (video.*answer) ? int((video.*answer)->size()) : 0;
                found += here;
                foundIn += here > 0;
                totals[video.show] += here;
            }
            auto left = totals;
            // A button for a single line would take its place.
            for (qsizetype i = 0; i < left.size(); ++i)
                if (setup.perShow && left.at(i) > setup.perShow + 1 && !opened.contains(shows.at(i).folder)) left[i] = setup.perShow;
            for (const auto &video : std::as_const(videos)) {
                const auto room = std::min<qsizetype>(left.at(video.show), mostRows - (now.size() - named.size()));
                const auto here = (video.*answer).value_or(QList<Row>()).mid(0, std::max<qsizetype>(room, 0));
                left[video.show] -= int(here.size());
                now += here;
            }
        }
    }
    // Only what changed is replaced, so the list stays where it is while more episodes come in.
    qsizetype start = 0, end = 0;
    const auto shorter = std::min(now.size(), rows.size());
    while (start < shorter && now.at(start) == rows.at(start)) ++start;
    while (end < shorter - start && now.at(now.size() - 1 - end) == rows.at(rows.size() - 1 - end)) ++end;
    if (rows.size() > start + end) {
        beginRemoveRows({}, int(start), int(rows.size() - end - 1));
        rows.remove(start, rows.size() - end - start);
        endRemoveRows();
    }
    if (!waits && !(marks == LineMatch::Query(words))) {
        marks = LineMatch::Query(words);
        if (!rows.isEmpty()) emit dataChanged(index(0), index(int(rows.size()) - 1), {Text});
    }
    if (now.size() > start + end) {
        beginInsertRows({}, int(start), int(now.size() - end - 1));
        for (auto i = start; i < now.size() - end; ++i) rows.insert(i, now.at(i));
        endInsertRows();
    }
}

QList<int> LineSearch::indexes(State state) const {
    QList<int> result;
    for (int i = 0; i < videos.size(); ++i) if (videos.at(i).state == state) result << i;
    return result;
}

QStringList LineSearch::files(State state) const {
    QStringList result;
    for (const int episode : indexes(state)) result << path(episode);
    return result;
}

QVariantList LineSearch::groups() const {
    QVariantList result;
    for (qsizetype i = named.size(); i < rows.size();) {
        const int show = videos.at(rows.at(i).episode).show;
        QVariantList lines;
        int before = -1;
        for (; i < rows.size() && videos.at(rows.at(i).episode).show == show; ++i) {
            const auto &row = rows.at(i);
            const auto file = path(row.episode);
            lines.append(QVariantMap{{"path", file}, {"code", code(file)}, {"title", title(file)}, {"first", row.episode != before},
                                     {"time", row.time}, {"line", marks.marked(row.text)}, {"spoken", row.text}});
            before = row.episode;
        }
        QStringList without;
        if (!reading()) for (const auto &video : std::as_const(videos)) if (video.show == show && video.state == State::Wordless) without << video.path;
        const auto &one = shows.at(show);
        result.append(QVariantMap{{"folder", one.folder}, {"away", one.away}, {"drive", one.drive}, {"lines", lines}, {"total", totals.value(show)},
                                  {"more", std::max(0, totals.value(show) - int(lines.size()))}, {"wordless", without},
                                  {"wordlessNote", without.isEmpty() ? QString() : tr("No text subtitles in %1").arg(list(without, true))}});
    }
    return result;
}

QString LineSearch::awayNote() const {
    if (!searching()) return {};
    QSet<QString> drives;
    int missing = 0;
    for (int i = 0; i < shows.size(); ++i) {
        if (!shows.at(i).away || std::any_of(videos.cbegin(), videos.cend(), [&](const Video &video) { return video.show == i && video.state != State::Missing; })) continue;
        ++missing;
        drives.insert(shows.at(i).drive);
    }
    if (!missing) return {};
    const auto count = missing == 1 ? tr("1 show") : tr("%1 shows").arg(missing);
    const auto drive = drives.size() == 1 ? *drives.cbegin() : QString();
    return drive.isEmpty() ? tr("Not searched: %1 on a drive that isn’t connected").arg(count) : tr("Not searched: %1 on “%2”").arg(count, drive);
}

QString LineSearch::summary() const {
    if (!searching()) return {};
    const auto all = std::count_if(videos.cbegin(), videos.cend(), [](const Video &video) { return !video.audio; });
    // The files are looked at first. If they were all read before, that takes no time.
    if (const auto waiting = files(State::Waiting).size(); reading() && waiting) {
        const auto progress = tr("Reading %1 of %2…").arg(all - waiting + 1).arg(all);
        return percent ? tr("%1 %2%").arg(progress).arg(percent) : progress;
    }
    if (!found && working()) return tr("Searching…");
    // Nobody knows yet what the others say.
    if (!found) return unread() ? QString() : tr("No lines found");
    const auto lines = found == 1 ? tr("1 line") : tr("%1 lines").arg(found);
    return foundIn == 1 ? tr("%1 in 1 episode").arg(lines) : tr("%1 in %2 episodes").arg(lines).arg(foundIn);
}

// "S01E05 and S01E09", or how many there are. The numbers alone don't say which show it is.
QString LineSearch::list(const QStringList &files, bool sameShow) const {
    if (files.size() == 1) return sameShow ? code(files.first()) : tr("1 episode");
    if (files.size() == 2 && sameShow) return tr("%1 and %2").arg(code(files.first()), code(files.last()));
    return tr("%1 episodes").arg(files.size());
}

QString LineSearch::wordlessNote() const {
    const auto without = wordless();
    return without.isEmpty() || !searching() ? QString() : tr("No text subtitles in %1").arg(list(without, shows.size() < 2));
}

QString LineSearch::unreadNote() const {
    if (reading() || !searching()) return {};
    if (const auto silent = files(State::Silent); !silent.isEmpty()) return tr("The drive didn’t answer for %1").arg(list(silent, shows.size() < 2));
    const auto broken = files(State::Broken);
    return broken.isEmpty() ? QString() : tr("Couldn’t read %1").arg(list(broken, shows.size() < 2));
}

int LineSearch::row(int episode) const {
    for (int i = 0; i < rows.size() && rows.at(i).time < 0; ++i) if (rows.at(i).episode == episode) return i;
    return -1;
}

QString LineSearch::path(int episode) const {
    return episode < 0 || episode >= videos.size() ? QString() : videos.at(episode).path;
}

QString LineSearch::code(const QString &file) const {
    const auto parsed = setup.parse(file);
    if (!parsed.contains("episode")) return QFileInfo(file).completeBaseName();
    return QString("S%1E%2").arg(parsed["season"].toInt(), 2, 10, QChar('0')).arg(parsed["episode"].toInt(), 2, 10, QChar('0'));
}

QString LineSearch::title(const QString &file) const {
    const auto parsed = setup.parse(file);
    const auto name = parsed["suffix"].toString().simplified();
    return name.isEmpty() || !parsed.contains("episode") ? code(file) : code(file) + "  " + name;
}
