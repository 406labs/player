#include "SegmentRules.h"
#include <QDir>
#include <QFileInfo>
#include <QMap>
#include <QRegularExpression>
#include <algorithm>
#include <limits>

namespace EpisodeAudio {

// A number alone is an episode only among others like it: films can be called 1917 or 2012.
static bool numbered(int number, const QStringList &folder) {
    static const QRegularExpression digits(R"(\A\d{1,4}\z)");
    QMap<int,bool> numbers{{number,true}};
    for (const auto &name : folder)
        if (const auto base = QFileInfo(name).completeBaseName(); digits.match(base).hasMatch()) numbers.insert(base.toInt(),true);
    const auto sorted = numbers.keys();
    for (int i = 0; i+2 < sorted.size(); ++i)
        if (sorted[i+2]-sorted[i] <= farthest && sorted[i] <= number && number <= sorted[i+2]) return true;
    return false;
}

Episode episodeOf(const QString &path, const QStringList &folder) {
    static const QRegularExpression pattern(R"((?:(?:^|[ ._-])s(\d{1,2})e(\d+)|[ ._-](\d{1,2})x(\d+)|[ _]-[ _](\d+)|episode[ ._-]*(\d+)))",
                                            QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression alone(R"(\A\d{1,4}\z)"), separators("[ ._-]+");
    // A new episode often arrives as "[Group] Show S2 - 07" and is renamed to "Show S02E07" later.
    static const QRegularExpression article(R"(\A(?:the|an?) (?=.))");
    static const QRegularExpression group(R"(\A(?:\s*\[[^\]]*\])+[ ._-]*)"), suffix(R"( (?:s|season )(\d{1,2})\z| (\d)(?:st|nd|rd|th) season\z)");
    const QFileInfo info(path);
    if (const auto base = info.completeBaseName(); alone.match(base).hasMatch()) {
        const int number = base.toInt();
        return numbered(number,folder) ? Episode{info.path(),1,number} : Episode{info.path()};
    }
    const auto name = info.fileName().remove(group);
    const auto m = pattern.match(name);
    // Files without a number still belong together when they share a folder.
    if (!m.hasMatch()) return {info.path()};
    auto show = name.left(m.capturedStart()).toLower().replace(separators," ").trimmed();
    auto season = m.captured(1)+m.captured(3);
    if (const auto s = suffix.match(show); season.isEmpty() && s.hasMatch()) {
        season = s.captured(1)+s.captured(2);
        show.truncate(s.capturedStart());
    }
    show.remove(article);
    return {show.isEmpty() ? info.path() : show,season.isEmpty() ? 1 : season.toInt(),
            (m.captured(2)+m.captured(4)+m.captured(5)+m.captured(6)).toInt()};
}

int distance(const Episode &a, const Episode &b) {
    if (!a.known() || !b.known()) return std::numeric_limits<int>::max();
    return qAbs((a.season-b.season)*10000 + a.number-b.number);
}

Kind kindOf(Span segment, double duration) {
    if (segment.first < duration/4) return Kind::Intro;
    return segment.first < duration*3/4 ? Kind::Break : Kind::Outro;
}

void separate(QList<Segment> &segments) {
    for (int i = 1; i < segments.size(); ++i) {
        auto &before = segments[i-1], &after = segments[i];
        if (before.span.second <= after.span.first) continue;
        if (after.startCut && !before.endCut) { before.span.second = after.span.first; before.endCut = true; }
        else { after.span.first = before.span.second; after.startCut = before.endCut; }
    }
}

Span roomFor(const QList<Span> &segments, int which) {
    Span room{-1e9,1e9};
    for (int i = 0; i < segments.size(); ++i) {
        if (i < which) room.first = qMax(room.first,segments[i].second);
        if (i > which) room.second = qMin(room.second,segments[i].first);
    }
    return room;
}

bool accepted(const QString &path, const Episode &episode, Kind kind, double seconds, const QList<Vote> &votes) {
    if (seconds < shortest) return false;
    const bool brief = seconds < longEnough;
    if (brief && !episode.known()) return false;

    // One vote per episode, however many copies or dubs of it there are.
    struct Count { bool present = false, strong = false; };
    QMap<QPair<int,int>,Count> numbered;
    QMap<QString,Count> unnumbered;
    for (const auto &vote : votes) {
        if (vote.path == path || vote.episode.show != episode.show || (episode.known() && vote.episode == episode)) continue;
        if (brief && !vote.episode.known()) continue;
        auto &count = vote.episode.known() ? numbered[{vote.episode.season,vote.episode.number}] : unnumbered[vote.path];
        if (!vote.present || vote.shift > samePlace || (brief && vote.bits > closeMatch)) continue;
        count.present = true;
        count.strong |= vote.strong;
    }

    if (!brief) {
        int present = 0;
        bool strong = false;
        const auto add = [&](const Count &count) { present += count.present; strong |= count.strong; };
        std::for_each(numbered.cbegin(),numbered.cend(),add);
        std::for_each(unnumbered.cbegin(),unnumbered.cend(),add);
        // An episode can replay a long scene of another one at the same place, such as a film the characters watch
        // again, so a break always needs two others.
        return present >= 2 || (strong && kind != Kind::Break);
    }

    // Seasons follow one another: the first episode of one comes right after the last known one before it.
    QMap<int,int> last{{episode.season,episode.number}};
    for (auto it = numbered.cbegin(); it != numbered.cend(); ++it)
        last[it.key().first] = qMax(last.value(it.key().first),it.key().second);
    const auto position = [&](int season, int number) {
        for (auto it = last.cbegin(); it != last.cend() && it.key() < season; ++it) number += it.value();
        return number;
    };
    const int here = position(episode.season,episode.number);
    QList<QPair<int,bool>> near;
    for (auto it = numbered.cbegin(); it != numbered.cend(); ++it)
        if (const int away = qAbs(position(it.key().first,it.key().second)-here); away <= farthest)
            near.append({away,it.value().present});
    // Stable, so two episodes equally far away always keep the same order.
    std::stable_sort(near.begin(),near.end(),[](const auto &a, const auto &b) { return a.first < b.first; });
    near.resize(qMin<int>(near.size(),nearest));
    const auto present = std::count_if(near.cbegin(),near.cend(),[](const auto &n) { return n.second; });
    return present >= 2 && present*2 >= near.size();
}
}
