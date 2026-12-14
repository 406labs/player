#include "FingerprintLibrary.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QUuid>
#include <cstring>
#include <cmath>

namespace EpisodeAudio {
static QString digest(const QByteArray &data) {
    return QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex();
}

static QString identityKey(const QString &path, qint64 size, qint64 modified) {
    return digest(path.toUtf8() + ":" + QByteArray::number(size) + ":" + QByteArray::number(modified));
}
QString dismissalKey(const QString &path) {
    const QFileInfo info(path);
    return "segments/dismissed/" + identityKey(path, info.size(), info.lastModified().toMSecsSinceEpoch());
}

QString normalized(QString tag) {
    tag = tag.trimmed().toLower();
    if (tag == "und" || tag == "unknown") return {};
    const auto code = QLocale::languageToCode(QLocale::codeToLanguage(tag));
    return code.size() == 2 ? code : tag;
}

Recording Recording::fromFile(const QString &name, Track track, double duration) {
    const QFileInfo info(name);
    return {info.canonicalFilePath(),info.size(),info.lastModified().toMSecsSinceEpoch(),track,duration};
}

bool Recording::sameFile(const Recording &other) const {
    return path == other.path && size == other.size && modified == other.modified && track.stream == other.track.stream;
}

bool Recording::accepts(const Track &other) const {
    auto requested = normalized(other.language), stored = normalized(track.language);
    if (requested.isEmpty()) return track.ordinal == other.ordinal;
    if (stored.isEmpty()) return track.count == 1;
    return requested == stored && (track.count == 1 || track.ordinal == other.ordinal);
}

bool Recording::valid(Span s, bool ending) const {
    return s.first >= 0 && s.second <= duration && length(s) > 0 &&
           (ending ? s.first >= duration/2 : s.first < duration/2);
}

bool Recording::usable(bool ending) const {
    const auto key = "segments/dismissed/" + identityKey(path,size,modified);
    if (QSettings().value(key,0).toInt() & (ending ? 2 : 1)) return false;
    // Detached sources remain evidence. A replacement at the same path does not.
    if (!QDir::isAbsolutePath(path) || path.startsWith("//") || path.startsWith(":")) return true;
    QFileInfo info(path);
    return !info.exists() || (info.size() == size && info.lastModified().toMSecsSinceEpoch() == modified);
}

static QJsonObject encode(const Recording &r) {
    return {{"path",r.path},{"size",r.size},{"modified",r.modified},{"stream",r.track.stream},
            {"ordinal",r.track.ordinal},{"count",r.track.count},{"language",r.track.language},
            {"duration",r.duration},{"hash",r.hash},{"start",r.interval.first},{"end",r.interval.second},
            {"visualStart",r.visual.first},{"visualEnd",r.visual.second}};
}
static Recording decode(const QJsonObject &o) {
    return {o["path"].toString(),o["size"].toInteger(),o["modified"].toInteger(),
            {o["stream"].toInt(-1),o["ordinal"].toInt(-1),o["count"].toInt(),o["language"].toString()},
            o["duration"].toDouble(),o["hash"].toString(),{o["start"].toDouble(),o["end"].toDouble()},
            {o["visualStart"].toDouble(),o["visualEnd"].toDouble()}};
}
static bool valid(const Recording &r) {
    return !r.path.isEmpty() && r.size > 0 && r.modified > 0 && r.track.stream >= 0 &&
           r.track.ordinal >= 0 && r.track.count > r.track.ordinal && r.duration > 0 && r.hash.size() == 64;
}

static QJsonObject load(const QString &file) {
    QFile input(file);
    if (QFileInfo(file).isSymLink() || !input.open(QIODevice::ReadOnly) || input.size() > 2*1024*1024) return {};
    return QJsonDocument::fromJson(input.readAll()).object();
}
static Words unpack(const QJsonObject &obj, int limit) {
    const auto data = QByteArray::fromBase64(obj["words"].toString().toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
    if (data.size() % 4 || data.size() <= 180*4 || data.size() > limit*4) return {};
    Words words(data.size()/4);
    memcpy(words.data(),data.constData(),data.size());
    return words;
}
static bool writeCache(const QString &file, QJsonObject obj, const Words &words) {
    if (!QDir().mkpath(QFileInfo(file).absolutePath())) return false;
    const auto raw = QByteArray::fromRawData(reinterpret_cast<const char *>(words.data()),words.size()*4);
    obj.insert("words",QString::fromLatin1(raw.toBase64()));
    const auto bytes = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    QSaveFile out(file);
    return bytes.size() <= 2*1024*1024 && out.open(QIODevice::WriteOnly) && out.write(bytes) == bytes.size() && out.commit();
}

Library::Library(const QString &root, bool ending)
    : root(root), prefix(ending ? "end-" : "start-"), ending(ending) {
    if (root.isEmpty()) return;
    for (const auto &file : QDir(root).entryInfoList({prefix+"*.theme"},QDir::Files|QDir::NoSymLinks,QDir::Time)) {
        const auto obj = load(file.filePath());
        Theme theme{file.filePath(),unpack(obj,int((ending ? 335 : 215)/step)),
                    obj["offset"].toDouble(-1),obj["required"].toInt(),{}};
        if (theme.words.isEmpty() || theme.offset < 0 || (theme.required != 2 && theme.required != 3)) continue;
        QSet<QString> paths, hashes;
        for (const auto &item : obj["members"].toArray()) {
            const auto r = decode(item.toObject());
            if (!valid(r) || !r.valid(r.interval,ending)) break;
            if (theme.members.size() < theme.required) {
                if (!r.usable(ending)) break;
                paths.insert(r.path);
                hashes.insert(r.hash);
            }
            theme.members.append(r);
        }
        if (paths.size() != theme.required || hashes.size() != theme.required) continue;
        auto range = theme.members.first().interval;
        if (range.first >= theme.offset && range.second <= theme.offset+theme.words.size()*step+2*midpoint+3)
            themes.append(theme);
    }
}

QString Library::filename(const Recording &r) const {
    return QDir(root).filePath(prefix+digest(r.path.toUtf8())+"-"+QString::number(r.track.stream)+".window");
}

QStringList Library::observations() const {
    QStringList files;
    if (!root.isEmpty())
        for (const auto &item : QDir(root).entryInfoList({prefix+"*.window"},QDir::Files|QDir::NoSymLinks,QDir::Time))
            files.append(item.filePath());
    return files;
}

Window Library::read(const QString &file) const {
    const auto obj = load(file);
    auto source = decode(obj);
    if (!valid(source) || !source.usable(ending)) return {};
    auto words = unpack(obj,int((ending ? 600 : 900)/step)+32);
    if (words.isEmpty() || digest(QByteArray::fromRawData(reinterpret_cast<const char *>(words.data()),words.size()*4)) != source.hash) return {};
    return {source,words,scanStart(ending,source.duration)};
}
Window Library::cached(const Recording &r) const {
    if (root.isEmpty()) return {};
    auto file = filename(r);
    auto window = read(file);
    if (!r.sameFile(window.source)) return {};
    touch(file);
    return window;
}
void Library::touch(const QString &file) {
    QFile f(file);
    if (!QFileInfo(file).isSymLink() && f.open(QIODevice::ReadWrite|QIODevice::ExistingOnly))
        f.setFileTime(QDateTime::currentDateTimeUtc(),QFileDevice::FileModificationTime);
}
void Library::remember(const Window &window) const {
    if (!root.isEmpty() && !window.words.isEmpty()) writeCache(filename(window.source),encode(window.source),window.words);
}

void Library::save(Theme &theme, const QList<Recording> &members) const {
    if (root.isEmpty()) return;
    if (theme.file.isEmpty()) theme.file = QDir(root).filePath(prefix+QUuid::createUuid().toString(QUuid::WithoutBraces)+".theme");
    for (const auto &r : members) {
        auto it = std::find_if(theme.members.begin(),theme.members.end(),[&](const Recording &m){return m.sameFile(r);});
        if (it == theme.members.end()) theme.members.append(r);
        else if (r.visual.second) it->visual = r.visual;
    }
    QJsonArray list;
    for (const auto &m : std::as_const(theme.members)) list.append(encode(m));
    if (!writeCache(theme.file,{{"members",list},{"offset",theme.offset},{"required",theme.required}},theme.words)) return;
    // Never discard an observation until its compact replacement is durable.
    const auto &compacted = members.isEmpty() ? theme.members : members;
    for (const auto &m : compacted) QFile::remove(filename(m));
}

qint64 trim(const QString &cache, qint64 limit) {
    if (cache.isEmpty()) return 0;
    qint64 used = 0;
    for (const auto &item : QDir(cache).entryInfoList({"*.sig","*.window","*.theme"},QDir::Files|QDir::NoSymLinks,QDir::Time)) {
        if (used + item.size() > limit && QFile::remove(item.filePath())) continue;
        used += item.size();
    }
    return used;
}
}
