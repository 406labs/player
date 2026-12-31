#pragma once
#include "EpisodeText.h"
#include <QAbstractListModel>
#include <QSet>
#include <QThreadPool>
#include <QTimer>
#include <memory>

// Finds episodes by name, and the lines someone remembers in the subtitles of all episodes of a folder, or of all shows in
// History. The rows are the episodes whose name fits, then the lines, in the order of the episodes.
class LineSearch final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY queryChanged)
    // Whether the results can be seen. Nothing is read otherwise.
    Q_PROPERTY(bool active READ isActive WRITE setActive NOTIFY activeChanged)
    // Whether the query is long enough to look for lines.
    Q_PROPERTY(bool searching READ searching NOTIFY changed)
    // Whether the folder has videos. Songs have no lines.
    Q_PROPERTY(bool hasVideos READ hasVideos NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)
    // What was found so far, such as "5 lines in 3 episodes", or how far reading is.
    Q_PROPERTY(QString summary READ summary NOTIFY changed)
    Q_PROPERTY(bool reading READ reading NOTIFY changed)
    // Whether more can still be found.
    Q_PROPERTY(bool working READ working NOTIFY changed)
    // The videos without text to search, and why others were left out. They wait until everything was read.
    Q_PROPERTY(QStringList wordless READ wordless NOTIFY changed)
    Q_PROPERTY(QString wordlessNote READ wordlessNote NOTIFY changed)
    Q_PROPERTY(QString unreadNote READ unreadNote NOTIFY changed)
    // For a search that isn't eager: whether it may read files on its own, and how many wait for readAll().
    Q_PROPERTY(bool mayRead READ mayRead WRITE setMayRead NOTIFY changed)
    Q_PROPERTY(int unread READ unread NOTIFY changed)
    // The shows that couldn't be searched because their drive isn't connected.
    Q_PROPERTY(QString awayNote READ awayNote NOTIFY changed)
    // The lines by show, with the total of each. A show's "more" says how many aren't in the list.
    Q_PROPERTY(QVariantList groups READ groups NOTIFY changed)
public:
    enum Role { Name = Qt::UserRole, Episode, Time, Text, Spoken, Section };
    // How much reading may do right now: as much as it wants, a little now and then, or nothing.
    enum class Pace { Free, Rest, Wait };
    // A folder and its files in order.
    struct Show {
        QString folder;
        QStringList names;
        // Its drive isn't connected, and what that is called.
        bool away = false;
        QString drive = {};
        bool operator==(const Show &other) const { return folder == other.folder && names == other.names && away == other.away && drive == other.drive; }
    };
    struct Setup {
        // Where the text is saved, or empty.
        QString folder;
        std::function<bool(const QString &name, const QString &query)> matches;
        // The season, episode and title in a file name, as TVmaze::parse finds them.
        std::function<QVariantMap(const QString &file)> parse;
        std::function<Pace()> pace = [] { return Pace::Free; };
        // Milliseconds without a sign of life until a drive counts as silent.
        int patience = 15000;
        // Reads files as soon as someone searches. Otherwise it needs a longer word, a pause in milliseconds, and setMayRead.
        bool eager = true;
        int settling = 1000;
        // The lines of a show until someone wants more, or 0 for all.
        int perShow = 0;
        // Tests hold these up, as a silent drive would.
        std::function<EpisodeText::Source(const QString &)> look = EpisodeText::look;
        std::function<EpisodeText::Outcome(const EpisodeText::Source &, EpisodeText::Text &, const EpisodeText::Ask &, const EpisodeText::Progress &)> read =
            EpisodeText::read;
    };
    explicit LineSearch(Setup setup);
    ~LineSearch() override;

    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : int(rows.size()); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    // The files of the open folder, in order. While they're read again, there are none, and the old ones stay.
    void setEpisodes(const QString &folder, const QStringList &names) { setShows({{folder, names}}); }
    // The same for several folders. One whose drive is away can go without names.
    void setShows(QList<Show> shows);
    // The cards of History.
    Q_INVOKABLE void setCards(const QVariantList &cards);
    // The language of the subtitles that are shown. A line that several tracks have is shown in it.
    void setLanguage(const QString &language);
    // The videos in History. Text is only saved for their folders.
    void setHistory(const QStringList &videos);
    // The files, their subtitles or their timing may have changed.
    void recheck();

    QString query() const { return words; }
    void setQuery(const QString &text);
    bool isActive() const { return active; }
    void setActive(bool value);
    int count() const { return int(rows.size()); }
    bool searching() const;
    bool hasVideos() const;
    bool reading() const { return bool(session); }
    bool working() const { return session || question || typing.isActive() || (settling.isActive() && !setup.eager && mayGoOn() && unread()); }
    QString summary() const;
    QStringList wordless() const { return reading() ? QStringList() : files(State::Wordless); }
    QString wordlessNote() const;
    QString unreadNote() const;
    bool mayRead() const { return allowed; }
    void setMayRead(bool value);
    int unread() const { return int(files(State::Unread).size()); }
    QString awayNote() const;
    QVariantList groups() const;
    Q_INVOKABLE void readAll();
    Q_INVOKABLE void showMore(const QString &folder);
    // The row of an episode in the list, or -1.
    Q_INVOKABLE int row(int episode) const;
    Q_INVOKABLE QString path(int episode) const;
    // "S01E03", or the file's name if it doesn't say.
    Q_INVOKABLE QString code(const QString &file) const;
    // "S01E03  The Ferry Bell"
    Q_INVOKABLE QString title(const QString &file) const;
signals:
    void queryChanged();
    void activeChanged();
    void changed();
private:
    struct Row {
        int episode = -1;
        // Negative for the episode itself.
        double time = -1;
        QString text;
        bool operator==(const Row &other) const { return episode == other.episode && time == other.time && text == other.text; }
    };
    enum class State { Unknown, Unread, Waiting, Read, Wordless, Silent, Broken, Missing };
    struct Video {
        QString name, path;
        int show = 0;
        bool audio = false, away = false;
        State state = State::Unknown;
        // Still to be looked at, or to be read.
        bool pending = false;
        QByteArray stamp;
        EpisodeText::Text text;
        QList<SubtitleTiming> timings;
        // Changes with the lines or their times.
        int revision = 0;
        // The lines with the words, and those with a typo in one of them. Nothing until someone has looked.
        std::optional<QList<Row>> exact, similar;
    };
    struct Session;
    struct Question;
    static void work(const std::shared_ptr<Session> &session);
    void start();
    void begin(const QList<int> &episodes, bool reads);
    // Whether the words are more than the beginning of one, in any language.
    bool longEnough() const;
    bool mayGoOn() const { return active && searching() && (asked || (allowed && longEnough())); }
    void permit();
    void stop();
    void watch();
    void receive(int episode, const EpisodeText::Source &source, const std::optional<EpisodeText::Text> &text, State state);
    void finish();
    void ended(const std::shared_ptr<Session> &one);
    void update();
    void ask();
    void show();
    void forgetAnswers();
    void matchNames();
    static QList<Row> find(int episode, const EpisodeText::Text &text, const QList<SubtitleTiming> &timings, const Question &question);
    QList<int> indexes(State state) const;
    QStringList files(State state) const;
    QString list(const QStringList &files, bool sameShow) const;

    const Setup setup;
    const std::shared_ptr<EpisodeText::Shelf> shelf;
    // One reads and waits for drives. The other goes through the text that is here.
    QThreadPool threads, finder;
    QString words, preferred;
    QList<Show> shows;
    QList<Video> videos;
    // The episodes whose name fits.
    QList<int> named;
    QList<Row> rows;
    int found = 0, foundIn = 0;
    // The lines of each show, and those that show all of them.
    QList<int> totals;
    QSet<QString> opened;
    bool active = false, stale = true;
    // Whether unread files may be read, and whether someone asked for it.
    bool allowed = false, asked = false;
    // The one whose results count, and all that haven't ended. A silent drive can keep one for as long as it likes.
    std::shared_ptr<Session> session;
    // How much of the file it has read, in percent, once that takes long enough to wonder.
    int percent = 0;
    QList<std::shared_ptr<Session>> sessions;
    int stuck = 0;
    std::shared_ptr<Question> question;
    // Whether the lines in the list are for these words, and which words they show in bold.
    bool answered = false;
    LineMatch::Query marks{{}};
    // Someone may still be typing, and episodes come one by one. The text goes a while after the search was closed.
    QTimer typing, settling, watching, arriving, leaving;
};
