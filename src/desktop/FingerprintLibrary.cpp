#include "FingerprintLibrary.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QSaveFile>
#include <QSettings>
#include <QUuid>
#include <algorithm>
#include <cstring>
#include <cmath>

namespace EpisodeAudio {
static QString digest(const QByteArray &data) {
    return QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex();
}

static QString identityKey(const QString &path, qint64 size, qint64 modified) {
    return digest(path.toUtf8() + ":" + QByteArray::number(size) + ":" + QByteArray::number(modified));
}
QString dismissalKey(const QString &path, qint64 size, qint64 modified) {
    return "segments/dismissed/" + identityKey(path, size, modified);
}

QString normalized(QString tag) {
    tag = tag.trimmed().toLower();
    if (tag == "und" || tag == "unknown") return {};
    const auto code = QLocale::languageToCode(QLocale::codeToLanguage(tag));
    return code.size() == 2 ? code : tag;
}

Recording Recording::fromFile(const QString &name, Track track, double duration) {
    const QFileInfo info(name);
    return {info.canonicalFilePath(),info.size(),info.lastModified().toMSecsSinceEpoch(),track,duration,{},{},{}};
}

bool Recording::sameFile(const Recording &other) const {
    return path == other.path && size == other.size && modified == other.modified && track.stream == other.track.stream;
}

const Member *Theme::member(const Recording &r) const {
    const auto it = std::find_if(members.cbegin(),members.cend(),[&](const Member &m) { return m.source.sameFile(r); });
    return it == members.cend() ? nullptr : &*it;
}
bool Theme::checked(const Recording &r) const {
    return member(r) || std::any_of(without.cbegin(),without.cend(),[&](const Without &w) { return w.sound == r.sound(); });
}

static QJsonArray encode(Span s) { return {s.first,s.second}; }
static Span decodeSpan(const QJsonValue &v) { return {v[0].toDouble(),v[1].toDouble()}; }
static QJsonObject encode(const Recording &r) {
    return {{"path",r.path},{"size",r.size},{"modified",r.modified},{"stream",r.track.stream},
            {"ordinal",r.track.ordinal},{"count",r.track.count},{"language",r.track.language},
            {"duration",r.duration},{"hash",r.hash},{"original",r.original},
            {"show",r.episode.show},{"season",r.episode.season},{"number",r.episode.number}};
}
static Recording decode(const QJsonObject &o) {
    return {o["path"].toString(),o["size"].toInteger(),o["modified"].toInteger(),
            {o["stream"].toInt(-1),o["ordinal"].toInt(-1),o["count"].toInt(),o["language"].toString()},
            o["duration"].toDouble(),{o["show"].toString(),o["season"].toInt(1),o["number"].toInt(-1)},
            o["hash"].toString(),o["original"].toString()};
}
static bool valid(const Recording &r) {
    return !r.path.isEmpty() && r.size > 0 && r.modified > 0 && r.track.stream >= 0 &&
           r.track.ordinal >= 0 && r.track.count > r.track.ordinal && r.duration > 0 && !r.hash.isEmpty();
}
static bool within(Span s, double duration) { return s.first >= 0 && s.second <= duration && length(s) > 0; }

constexpr qint64 largest = 2*1024*1024;
static QJsonObject load(const QString &file) {
    QFile input(file);
    if (QFileInfo(file).isSymLink() || !input.open(QIODevice::ReadOnly) || input.size() > largest) return {};
    return QJsonDocument::fromJson(input.readAll()).object();
}
static bool store(const QString &file, const QJsonObject &object) {
    if (!QDir().mkpath(QFileInfo(file).absolutePath())) return false;
    const auto bytes = QJsonDocument(object).toJson(QJsonDocument::Compact);
    QSaveFile out(file);
    return bytes.size() <= largest && out.open(QIODevice::WriteOnly) && out.write(bytes) == bytes.size() && out.commit();
}
static void setTime(const QString &file, const QDateTime &time) {
    QFile f(file);
    if (!QFileInfo(file).isSymLink() && f.open(QIODevice::ReadWrite|QIODevice::ExistingOnly))
        f.setFileTime(time,QFileDevice::FileModificationTime);
}

static QByteArray raw(const Words &words) {
    return QByteArray::fromRawData(reinterpret_cast<const char *>(words.constData()),words.size()*4);
}
static Words unpack(const QJsonValue &value) {
    const auto data = QByteArray::fromBase64(value.toString().toLatin1(),QByteArray::AbortOnBase64DecodingErrors);
    if (data.size() % 4 || data.size() <= 180*4) return {};
    Words words(data.size()/4);
    memcpy(words.data(),data.constData(),data.size());
    return words;
}
static QJsonObject encode(const Part &p) {
    return {{"offset",p.offset},{"last",p.last},{"words",QString::fromLatin1(raw(p.words).toBase64())}};
}
static Part decodePart(const QJsonObject &o) { return {unpack(o["words"]),o["offset"].toDouble(-1),o["last"].toBool()}; }
QString soundOf(const QList<Part> &parts) {
    QCryptographicHash hash(QCryptographicHash::Sha256);
    for (const auto &p : parts) hash.addData(raw(p.words));
    return hash.result().toHex().left(24);
}

// File names tell the show, the episode and the video, to pick files without opening them.
static QString showKey(const QString &show) { return digest(show.toUtf8()).left(16); }
static QString fileKey(const Recording &r) { return digest(r.path.toUtf8()).left(24); }
static QString printName(const Recording &r) {
    return QString("%1-%2.%3-%4-%5.print").arg(showKey(r.episode.show)).arg(r.episode.season).arg(r.episode.number)
        .arg(fileKey(r)).arg(r.track.stream);
}
static QStringList list(const QString &root, const QString &pattern) {
    QStringList files;
    if (!root.isEmpty())
        for (const auto &item : QDir(root).entryInfoList({pattern},QDir::Files|QDir::NoSymLinks,QDir::Time)) files.append(item.filePath());
    return files;
}

static Print readPrint(const QString &file) {
    const auto o = load(file);
    Print print{decode(o),{},o["complete"].toBool(),{}};
    for (const auto &p : o["parts"].toArray()) print.parts.append(decodePart(p.toObject()));
    for (const auto &c : o["compared"].toArray()) print.compared.append(c.toString());
    const bool ok = valid(print.source) && !print.parts.isEmpty() && print.source.hash == soundOf(print.parts) &&
        std::all_of(print.parts.cbegin(),print.parts.cend(),[](const Part &p) { return !p.words.isEmpty() && p.offset >= 0; });
    return ok ? print : Print{};
}
static bool writePrint(const QString &root, const Print &print) {
    QJsonArray parts;
    for (const auto &p : print.parts) parts.append(encode(p));
    auto object = encode(print.source);
    object.insert("complete",print.complete);
    object.insert("parts",parts);
    object.insert("compared",QJsonArray::fromStringList(print.compared));
    return store(QDir(root).filePath(printName(print.source)),object);
}

static QJsonObject encode(const View &view) {
    QJsonArray times, cuts;
    for (const double time : view.times) times.append(time);
    for (const auto &cut : view.cuts) cuts.append(QJsonArray{cut.time,cut.amount});
    return {{"span",encode(view.span)},{"times",times},{"cuts",cuts},{"frames",QString::fromLatin1(view.frames.toBase64())}};
}
static View decodeView(const QJsonObject &o) {
    View view{decodeSpan(o["span"]),{},{},QByteArray::fromBase64(o["frames"].toString().toLatin1())};
    for (const auto &time : o["times"].toArray()) view.times.append(time.toDouble());
    for (const auto &cut : o["cuts"].toArray()) view.cuts.append({cut[0].toDouble(),cut[1].toDouble()});
    return length(view.span) > 0 && view.frames.size() == view.times.size()*View::size &&
           std::is_sorted(view.times.cbegin(),view.times.cend()) ? view : View{};
}

static Theme readTheme(const QString &file) {
    const auto o = load(file);
    Theme theme{file,decodePart(o),decodeSpan(o["interval"]),{},{}};
    for (const auto &item : o["members"].toArray()) {
        const auto object = item.toObject();
        Member m{decode(object),{}};
        for (const auto &p : object["places"].toArray()) {
            const auto place = p.toObject();
            m.places.append({decodeSpan(place["span"]),place["bits"].toDouble(32),place["strong"].toBool(),
                             decodeSpan(place["edges"]),place["settled"].toBool(),place["rules"].toInt()});
            if (!within(m.places.last().span,m.source.duration)) return {};
        }
        if (!valid(m.source) || m.places.isEmpty()) return {};
        theme.members.append(m);
    }
    for (const auto &item : o["without"].toArray())
        theme.without.append({item[0].toString(),{item[1].toString(),item[2].toInt(),item[3].toInt(-1)}});
    const auto &p = theme.part;
    const bool ok = !p.words.isEmpty() && p.offset >= 0 && theme.members.size() > 1 && length(theme.interval) > 0 &&
        theme.interval.first >= p.offset && theme.interval.second <= p.time(int(p.words.size()))+midpoint+3;
    return ok ? theme : Theme{};
}
static bool writeTheme(const Theme &theme) {
    QJsonArray members, without;
    for (const auto &m : theme.members) {
        auto object = encode(m.source);
        QJsonArray places;
        for (const auto &p : m.places)
            places.append(QJsonObject{{"span",encode(p.span)},{"bits",p.bits},{"strong",p.strong},
                                      {"edges",encode(p.exact)},{"settled",p.compared},{"rules",p.rules}});
        object.insert("places",places);
        members.append(object);
    }
    for (const auto &w : theme.without) without.append(QJsonArray{w.sound,w.episode.show,w.episode.season,w.episode.number});
    auto object = encode(theme.part);
    object.insert("interval",encode(theme.interval));
    object.insert("members",members);
    object.insert("without",without);
    return store(theme.file,object);
}

Library::Library(const QString &root, const Episode &episode) : root(root), prefix(showKey(episode.show)+"-"), episode(episode) {
    for (const auto &file : list(root,prefix+"*.theme"))
        if (const auto theme = readTheme(file); !theme.members.isEmpty()) themes.append(theme);
    // Long-running shows have hundreds of episodes, and only the nearest matter.
    constexpr int most = 40;
    QList<QPair<int,QString>> files;
    for (const auto &path : list(root,prefix+"*.print")) {
        const auto numbers = QFileInfo(path).fileName().section('-',1,-3).split('.');
        files.append({distance(episode,{episode.show,numbers.value(0).toInt(),numbers.value(1).toInt()}),path});
    }
    std::stable_sort(files.begin(),files.end(),[](const auto &a, const auto &b) { return a.first < b.first; });
    for (const auto &file : std::as_const(files)) {
        if (prints.size() == most) break;
        if (const auto print = readPrint(file.second); !print.parts.isEmpty()) prints.append(print);
    }
}

void Library::add(const Print &print) {
    const auto it = std::find_if(prints.begin(),prints.end(),[&](const Print &p) {
        return p.source.path == print.source.path && p.source.track.stream == print.source.track.stream;
    });
    if (it != prints.end()) *it = print;
    else prints.append(print);
    std::stable_sort(prints.begin(),prints.end(),[&](const Print &a, const Print &b) {
        return distance(episode,a.source.episode) < distance(episode,b.source.episode);
    });
}

QList<Print> Library::saved(const Recording &r) const {
    QList<Print> found;
    for (const auto &file : list(root,"*-"+fileKey(r)+"-*.print")) {
        const auto print = readPrint(file);
        if (print.source.path != r.path || print.source.size != r.size || print.source.modified != r.modified) continue;
        setTime(file,QDateTime::currentDateTimeUtc());
        found.append(print);
    }
    return found;
}

void Library::save(const Print &print) const {
    if (root.isEmpty() || !writePrint(root,print)) return;
    // The episode number of a file can change with the files around it.
    for (const auto &old : list(root,"*-"+fileKey(print.source)+"-"+QString::number(print.source.track.stream)+".print"))
        if (QFileInfo(old).fileName() != printName(print.source)) QFile::remove(old);
}

void Library::save(Theme &theme) const {
    if (root.isEmpty()) return;
    if (theme.file.isEmpty()) theme.file = QDir(root).filePath(prefix+QUuid::createUuid().toString(QUuid::WithoutBraces)+".theme");
    writeTheme(theme);
}

static QString viewsFile(const QString &root, const Recording &r) { return QDir(root).filePath(fileKey(r)+".views"); }
QList<View> Library::views(const Recording &r) const {
    if (const auto it = seen.constFind(r.path); it != seen.cend()) return *it;
    QList<View> all;
    const auto o = root.isEmpty() ? QJsonObject{} : load(viewsFile(root,r));
    if (o["path"].toString() == r.path && o["size"].toInteger() == r.size && o["modified"].toInteger() == r.modified)
        for (const auto &item : o["views"].toArray())
            if (const auto view = decodeView(item.toObject()); !view.times.isEmpty()) all.append(view);
    if (!all.isEmpty()) setTime(viewsFile(root,r),QDateTime::currentDateTimeUtc());
    return *seen.insert(r.path,all);
}

void Library::save(const Recording &r, View view) {
    auto all = views(r);
    // Every other episode asks for the same place a little earlier or later.
    for (int i = int(all.size()); i--;)
        if (all[i].span.first <= view.span.second && view.span.first <= all[i].span.second) view = view.joined(all.takeAt(i));
    all.append(view);
    seen.insert(r.path,all);
    if (root.isEmpty()) return;
    QJsonArray items;
    for (const auto &v : std::as_const(all)) items.append(encode(v));
    store(viewsFile(root,r),{{"path",r.path},{"size",r.size},{"modified",r.modified},{"views",items}});
}

bool Library::usable(const Recording &r, double time) const {
    const auto key = identityKey(r.path,r.size,r.modified);
    auto it = dismissed.constFind(key);
    if (it == dismissed.cend()) {
        int state = QSettings().value("segments/dismissed/"+key,0).toInt();
        // Detached sources remain evidence. A replacement at the same path does not.
        if (QDir::isAbsolutePath(r.path) && !r.path.startsWith("//") && !r.path.startsWith(":")) {
            const QFileInfo info(r.path);
            if (info.exists() && (info.size() != r.size || info.lastModified().toMSecsSinceEpoch() != r.modified)) state = -1;
        }
        it = dismissed.insert(key,state);
    }
    return *it >= 0 && !(*it & (time < r.duration/2 ? 1 : 2));
}

// Up to 1.11, signatures-v2 held windows, each the first 15 minutes or the last 10 of a file, and themes that
// two or three files had agreed on. Their names begin with the end of the file they came from.
// Returns false when it couldn't be written, to try again at the next launch.
static bool convertTheme(const QJsonObject &o, bool ending, const QString &name, const QFileInfo &file, const QString &cache) {
    const int required = o["required"].toInt();
    Theme theme{{},{unpack(o["words"]),o["offset"].toDouble(-1),false},{},{},{}};
    QStringList shows;
    for (const auto &item : o["members"].toArray()) {
        const auto object = item.toObject();
        Member m{decode(object),{}};
        m.source.episode = episodeOf(m.source.path,{});
        const Span span{object["start"].toDouble(),object["end"].toDouble()};
        if (!valid(m.source) || !within(span,m.source.duration)) return true;
        // Only a near-perfect match could make a theme of two files.
        m.places.append({span,theme.members.isEmpty() ? 0. : 32.,required == 2 && theme.members.size() < 2,{}});
        theme.members.append(m);
        if (!shows.contains(m.source.episode.show)) shows.append(m.source.episode.show);
    }
    if (theme.part.words.isEmpty() || theme.members.size() < 2) return true;
    theme.interval = theme.members.first().places.first().span;
    theme.part.last = ending && qAbs(theme.interval.second-theme.duration()) < .05;
    // It can have members of several shows, as their titles are spelled differently.
    for (const auto &show : std::as_const(shows)) {
        theme.file = QDir(cache).filePath(showKey(show)+"-"+name+".theme");
        if (QFile::exists(theme.file)) continue;
        if (!writeTheme(theme)) return false;
        setTime(theme.file,file.lastModified());
    }
    return true;
}

void convert(const QString &older, const QString &cache) {
    if (older.isEmpty() || cache.isEmpty()) return;
    const auto record = QDir(cache).filePath("converted.json");
    auto done = load(record);
    struct Window { Print print; QDateTime used; QStringList names; };
    QHash<QString,Window> windows;
    bool changed = false;
    for (const auto &item : QDir(older).entryInfoList({"start-*","end-*"},QDir::Files|QDir::NoSymLinks,QDir::Time)) {
        // An older version used in between leaves more to convert.
        const auto name = item.fileName();
        const auto stamp = item.lastModified().toMSecsSinceEpoch();
        if (done[name].toInteger() == stamp) continue;
        done[name] = stamp;
        changed = true;
        const bool ending = name.startsWith("end-");
        const auto object = load(item.filePath());
        if (name.endsWith(".theme")) {
            if (!convertTheme(object,ending,item.completeBaseName().section('-',1),item,cache)) done.remove(name);
            continue;
        }
        auto source = decode(object);
        const auto words = unpack(object["words"]);
        if (!name.endsWith(".window") || !valid(source) || words.isEmpty() || source.hash != digest(raw(words))) continue;
        source.episode = episodeOf(source.path,{});
        const double offset = ending ? qMax(source.duration/2,source.duration-600) : 0;
        const Part part{words,offset,offset+words.size()*step+2*midpoint > source.duration-3};
        auto &w = windows[QString("%1|%2|%3|%4").arg(source.track.stream).arg(source.size).arg(source.modified).arg(source.path)];
        if (w.print.parts.isEmpty()) w = {{source,{},false,{}},item.lastModified(),{}};
        w.names.append(name);
        if (ending) w.print.parts.append(part);
        else w.print.parts.prepend(part);
    }
    for (auto &w : windows) {
        w.print.source.hash = soundOf(w.print.parts);
        const auto file = QDir(cache).filePath(printName(w.print.source));
        // Converting doesn't make old data look recently used.
        if (QFile::exists(file)) continue;
        if (writePrint(cache,w.print)) setTime(file,w.used);
        else for (const auto &name : std::as_const(w.names)) done.remove(name);
    }
    // Written last, so a conversion that was cut off starts again and keeps what is there.
    if (changed) store(record,done);
}

qint64 trim(const QString &cache, qint64 limit, const QString &older) {
    qint64 used = 0;
    const auto keep = [&](const QString &folder, const QStringList &patterns) {
        if (folder.isEmpty()) return;
        for (const auto &item : QDir(folder).entryInfoList(patterns,QDir::Files|QDir::NoSymLinks,QDir::Time)) {
            if (used + item.size() > limit && QFile::remove(item.filePath())) continue;
            used += item.size();
        }
    };
    keep(cache,{"*.theme"});
    keep(cache,{"*.print"});
    keep(cache,{"*.views"});
    keep(older,{"*.sig","*.window","*.theme"});
    if (!limit && !cache.isEmpty()) QFile::remove(QDir(cache).filePath("converted.json"));
    return used;
}
}
