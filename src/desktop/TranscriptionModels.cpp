#include "TranscriptionModels.h"
#include "WhisperProcess.h"
#include <QDateTime>
#include <QFileInfo>
#include <QNetworkReply>
#include <QSettings>
#include <QStandardPaths>
#include <QStorageInfo>
#include <algorithm>
#include <utility>

namespace {
QString stampFor(const QString &path) {
    const QFileInfo info(path);
    if (!info.isFile() || !info.isReadable() || info.size() <= 0) return {};
    return QString::number(info.size()) + ":" + QString::number(info.lastModified().toMSecsSinceEpoch());
}

QString sizeLabel(qint64 bytes) {
    return QLocale().formattedDataSize(bytes, bytes < 1000000 ? 0 : 1, QLocale::DataSizeSIFormat);
}
}

TranscriptionModels::TranscriptionModels(QNetworkAccessManager &network, QString directory, QString helper,
                                         ModelCatalog catalog)
    : network(network),
      directory(directory.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/Models" : directory),
      helper(helper.isEmpty() ? WhisperProtocol::executable() : helper), catalog(std::move(catalog)) {
    const QSettings prefs;
    choice = prefs.value(this->catalog.area + "/choice").toString();
    if (choice.isEmpty()) {
        // Before choices had names, the model itself was saved.
        choice = prefs.value(this->catalog.area + "/preferred").toString();
        if (const auto role = roleOf(choice); !role.isEmpty()) choice = role;
    }
    const auto *model = find(choice);
    if (choice != "recommended" && (choice != "faster" || this->catalog.faster.isEmpty()) && (!model || model->detector))
        choice = "recommended";
    announced = preferred();
}

TranscriptionModels::~TranscriptionModels() { stop(); }

QString TranscriptionModels::roleOf(const QString &id) const {
    if (id.isEmpty()) return {};
    return id == catalog.recommended ? "recommended" : id == catalog.faster ? "faster" : QString();
}

QString TranscriptionModels::standIn(const QString &id) const {
    const auto candidates = QStringList{id} + predecessors(*find(id));
    for (const auto &candidate : candidates)
        if (!resolve(candidate).path.isEmpty()) return candidate;
    return installed(*find(id)) || candidates.size() == 1 ? id : candidates[1];
}

QString TranscriptionModels::preferred() const {
    if (choice == "recommended") return standIn(catalog.recommended);
    if (choice == "faster") return standIn(catalog.faster);
    // A model picked by name stays picked while its file is away, so
    // Settings can show what's wrong with it.
    return installed(*find(choice)) ? choice : standIn(catalog.latest(choice)->id);
}

QString TranscriptionModels::detector() const {
    for (const auto &model : catalog.models)
        if (model.detector) return model.id;
    return {};
}

QString TranscriptionModels::usable(const QString &language) const {
    const auto works = [&](const QString &id) { return !find(id)->detector && !find(id)->unsupported.contains(language); };
    const auto first = preferred();
    if (works(first) && !resolve(first).path.isEmpty()) return first;
    QStringList others{standIn(catalog.recommended)};
    if (!catalog.faster.isEmpty()) others << faster();
    // The catalogue runs from light to heavy.
    for (auto it = catalog.models.crbegin(); it != catalog.models.crend(); ++it) others << it->id;
    for (const auto &id : std::as_const(others)) if (works(id) && !resolve(id).path.isEmpty()) return id;
    return works(first) ? first : others.first();
}

QVariantList TranscriptionModels::offered() const {
    QVariantList list;
    const auto add = [&](const QString &id, const QString &name, const QString &detail) {
        list.append(QVariantMap{{"id", id}, {"name", name}, {"detail", detail}});
    };
    add(standIn(catalog.recommended), tr("Recommended"), tr("Best balance of speed and accuracy"));
    if (!catalog.faster.isEmpty()) add(faster(), tr("Faster"), tr("Less memory, but more mistakes"));
    return list;
}

bool TranscriptionModels::extraPass() const { return QSettings().value(catalog.area + "/extraPass").toBool(); }

void TranscriptionModels::setExtraPass(bool on) {
    if (on == extraPass()) return;
    QSettings().setValue(catalog.area + "/extraPass", on);
    emit changed();
}

QStringList TranscriptionModels::supporting(const QString &language) const {
    QStringList names;
    for (const auto &model : catalog.models)
        if (!model.detector && listed(model) && !model.unsupported.contains(language)) names << model.name;
    return names;
}

QString TranscriptionModels::key(const QString &id) const { return catalog.area + "/models/" + id + "/"; }

QString TranscriptionModels::managedPath(const Model &model) const {
    return QDir(directory).filePath(model.id + "-" + QString::fromLatin1(model.sha.left(12)) + "." +
                                    QFileInfo(model.url.fileName()).suffix());
}

bool TranscriptionModels::managed(const Model &model) const {
    const QSettings prefs;
    return prefs.value(key(model.id) + "link").toString().isEmpty() &&
           prefs.value(key(model.id) + "digest").toByteArray() == model.sha && QFileInfo::exists(managedPath(model));
}

bool TranscriptionModels::installed(const Model &model) const {
    return !QSettings().value(key(model.id) + "link").toString().isEmpty() || managed(model);
}

bool TranscriptionModels::housed(const Model &model) const {
    const auto linked = QSettings().value(key(model.id) + "link").toString();
    const QFileInfo file(linked);
    if (linked.isEmpty() || !file.isFile() || file.isSymLink() || file.canonicalPath() != QDir(directory).canonicalPath()) return false;
    for (const auto &other : catalog.models) {
        if (other.id == model.id) continue;
        const auto theirs = QSettings().value(key(other.id) + "link").toString();
        if ((!theirs.isEmpty() && QFileInfo(theirs) == file) || QFileInfo(managedPath(other)) == file) return false;
    }
    return true;
}

QStringList TranscriptionModels::predecessors(const Model &model) const {
    QStringList found;
    for (const auto &old : catalog.models) {
        if (old.replacedBy != model.id) continue;
        if (installed(old)) found.prepend(old.id);
        found += predecessors(old);
    }
    return found;
}

// Old models show only while they're on disk. Until one is updated it stands
// in for its replacement.
bool TranscriptionModels::listed(const Model &model) const {
    return installed(model) || active == model.id || (model.replacedBy.isEmpty() && predecessors(model).isEmpty());
}

void TranscriptionModels::notify() {
    const auto current = preferred();
    if (std::exchange(announced, current) != current) emit preferredChanged();
    emit changed();
}

bool TranscriptionModels::File::current() const {
    return !path.isEmpty() && !stamp.isEmpty() && stamp == stampFor(path);
}

TranscriptionModels::File TranscriptionModels::resolve(const QString &id) const {
    const auto *model = find(id);
    if (!model) return {};
    const auto key = this->key(id);
    QSettings prefs;
    const auto linked = prefs.value(key + "link").toString();
    File file{linked.isEmpty() ? managedPath(*model) : linked, prefs.value(key + "digest").toByteArray(),
              prefs.value(key + "stamp").toString()};
    const bool exact = linked.isEmpty() || model->exact;
    if (!file.current() || file.sha.size() != 64 || (exact && model->sha != file.sha)) return {};
    return file;
}

void TranscriptionModels::remember(const QString &id, const File &file, bool linked) {
    QSettings prefs;
    const auto key = this->key(id);
    if (linked) prefs.setValue(key + "link", file.path);
    else prefs.remove(key + "link");
    prefs.setValue(key + "stamp", file.stamp);
    prefs.setValue(key + "digest", file.sha);
}

void TranscriptionModels::setPreferred(const QString &id) {
    const auto *model = find(id);
    if (!model || model->detector || id == preferred()) return;
    const auto role = roleOf(catalog.latest(id)->id);
    // Picking an old model that has a replacement on disk means that model.
    choice = role.isEmpty() || standIn(catalog.latest(id)->id) != id ? id : role;
    QSettings().setValue(catalog.area + "/choice", choice);
    notify();
}

void TranscriptionModels::setInUse(const QString &model, bool enhanced) {
    inUse.clear();
    if (!model.isEmpty()) inUse.append(model);
    if (enhanced) inUse.append(detector());
    notify();
}

void TranscriptionModels::reserve(const QStringList &ids) {
    if (reserved == ids) return;
    reserved = ids;
    notify();
}

void TranscriptionModels::refresh() { notify(); }

QVariantList TranscriptionModels::items() const {
    QVariantList list;
    QSettings prefs;
    for (const auto &m : catalog.models) {
        if (!listed(m)) continue;
        const auto linked = prefs.value(key(m.id) + "link").toString();
        const auto file = resolve(m.id);
        const bool ready = !file.path.isEmpty(), managed = this->managed(m);
        const auto *latest = catalog.latest(m.id);
        const auto role = standIn(latest->id) == m.id ? roleOf(latest->id) : QString();
        QVariantMap update;
        if (latest != &m && !installed(*latest))
            update = {{"name", latest->name}, {"size", sizeLabel(latest->bytes)}, {"detail", latest->detail}};
        // An existing upstream file is only a candidate until the helper verifies it.
        QUrl candidate;
        if (m.exact && !m.detector && !ready && !managed && linked.isEmpty()) {
            const QFileInfo existing(QDir(directory), m.url.fileName());
            if (existing.isFile() && existing.size() == m.bytes)
                candidate = QUrl::fromLocalFile(existing.absoluteFilePath());
        }
        QString availability;
        if (ready) availability = tr("Ready");
        else if (!linked.isEmpty()) availability = tr("Missing or changed. Link again.");
        else if (managed) availability = tr("Changed. Remove before downloading again.");
        else if (candidate.isValid()) availability = tr("Found a local file. Verify it to use it.");
        else availability = tr("Available to download");
        // What it takes up on this computer, and who uses it.
        const bool housed = this->housed(m);
        const qint64 stored = managed ? QFileInfo(managedPath(m)).size() : linked.isEmpty() ? 0 : QFileInfo(linked).size();
        const auto use = locked(m.id) ? tr("Needed right now")
                       : m.detector ? extraPass() ? tr("In use") : QString()
                       : m.id == preferred() ? tr("Used by default")
                       : m.id == standIn(catalog.recommended) ? tr("Used for Recommended")
                       : !catalog.faster.isEmpty() && m.id == faster() ? tr("Used for Faster") : QString();
        const auto bytes = ready && file.sha != m.sha ? QFileInfo(file.path).size() : m.bytes;
        list.append(QVariantMap{{"id", m.id}, {"name", m.name}, {"detail", m.detail}, {"size", sizeLabel(bytes)},
                                {"host", m.url.host() == "github.com" ? "GitHub" : "Hugging Face"}, {"suffix", QFileInfo(m.url.fileName()).suffix()},
                                {"candidate", candidate}, {"ready", ready}, {"managed", managed}, {"link", linked}, {"availability", availability},
                                {"inUse", locked(m.id)}, {"detector", m.detector}, {"update", update},
                                {"stored", stored}, {"storedSize", stored > 0 ? sizeLabel(stored) : QString()},
                                {"housed", managed || housed}, {"erasable", managed || (housed && ready)},
                                {"used", !use.isEmpty()}, {"use", use.isEmpty() ? tr("Not used") : use},
                                {"variant", ready && file.sha != m.sha}, {"successor", latest == &m ? QString() : latest->name},
                                {"role", role == "recommended" ? tr("Recommended") : role == "faster" ? tr("Faster") : QString()}});
    }
    return list;
}

QVariantMap TranscriptionModels::missing(const QString &id, bool enhanced) const {
    qint64 bytes = 0;
    QStringList names, ids, links;
    if (!find(id)) return {};
    for (const auto &m : catalog.models) {
        if (m.id != id && !(enhanced && m.detector)) continue;
        if (!resolve(m.id).path.isEmpty()) continue;
        names.append(m.name + " (" + sizeLabel(m.bytes) + ")");
        ids.append(m.id);
        bytes += m.bytes;
        // A download takes the place of a linked file that's gone.
        if (const auto link = QSettings().value(key(m.id) + "link").toString(); !link.isEmpty()) links.append(link);
    }
    return {{"bytes", bytes}, {"size", sizeLabel(bytes)}, {"names", names}, {"ids", ids}, {"links", links}};
}

void TranscriptionModels::stop(const QString &reason, const QString &elsewhere) {
    if (reply) {
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
        reply = nullptr;
    }
    WhisperProtocol::reap(std::exchange(probe, nullptr), this);
    part.reset();
    staging.reset();
    failed = reason.isEmpty() ? QString() : replacing.isEmpty() ? active : replacing;
    active.clear();
    queue.clear();
    replacing.clear();
    message.clear();
    failure = reason;
    directions = elsewhere;
    notify();
    emit transferred();
}

void TranscriptionModels::cancel() { stop(); }

void TranscriptionModels::link(const QString &id, const QUrl &url) {
    const auto *model = find(id);
    if (busy() || !model || locked(id) || !url.isLocalFile()) return;
    active = id;
    const QString path = QFileInfo(url.toLocalFile()).absoluteFilePath();
    const auto stamp = stampFor(path);
    if (stamp.isEmpty()) { stop(tr("Choose a readable model file.")); return; }
    if (!resolve(id).path.isEmpty() && QSettings().value(key(id) + "link").toString().isEmpty()) {
        stop(tr("Remove the downloaded model before linking a different file."));
        return;
    }
    if (model->family.isEmpty()) {
        QFile file(path);
        QCryptographicHash found(QCryptographicHash::Sha256);
        if (file.size() != model->bytes || !file.open(QFile::ReadOnly) || !found.addData(&file) || found.result().toHex() != model->sha)
            stop(tr("Choose the original %1 file. Player couldn’t verify this copy.").arg(model->url.fileName()));
        else {
            remember(id, {path, model->sha, stamp}, true);
            stop();
        }
        return;
    }
    message = tr("Checking %1…").arg(model->name);
    failure.clear();
    directions.clear();
    probe = new WhisperProcess(this);
    connect(probe, &WhisperProcess::complete, this, [this, model, path, stamp](const QString &error) {
        const auto &result = probe->events;
        const bool matches = result.family == model->family;
        const auto known = std::find_if(catalog.models.begin(), catalog.models.end(), [&](const Model &m) {
            return m.family == result.family && (matches || m.replacedBy.isEmpty());
        });
        if (error == "missing") stop(tr("The model helper is missing. Reinstall Player and try again."));
        else if (model->exact && !model->detector &&
                 (!error.isEmpty() || result.digest != model->sha || stamp != stampFor(path)))
            stop(tr("Choose the original %1 file. Player couldn’t verify this copy.").arg(model->url.fileName()));
        else if (model->detector && (error == "changed" || (error.isEmpty() && result.digest != model->sha)))
            stop(tr("Choose the %1 speech detector file (%2).").arg(model->name, model->url.fileName()));
        else if (!error.isEmpty() || known == catalog.models.end() || result.digest.size() != 64 || stamp != stampFor(path))
            stop(tr("This file couldn’t be verified. Choose a compatible %1 GGML file.").arg(model->name));
        else if (!matches)
            stop(tr("This file belongs under %1. Choose a file for %2.").arg(known->name, model->name));
        else {
            remember(model->id, {path, result.digest, stamp}, true);
            stop();
        }
    });
    QJsonObject request{{"action", "probe"}, {"model", path}};
    if (model->detector) request["detector"] = true;
    if (model->exact) {
        request["family"] = model->family;
        request["digest"] = QString::fromLatin1(model->sha);
        request["bytes"] = model->bytes;
    }
    probe->run(helper, request);
    notify();
    emit transferred();
}

// Forgets a model and deletes its file only if Player downloaded it, or if
// asked to and the verified file is in Player's own folder.
bool TranscriptionModels::discard(const Model &model, bool linkedToo) {
    QSettings prefs;
    const auto key = this->key(model.id);
    if (prefs.value(key + "link").toString().isEmpty()) {
        const auto path = managedPath(model);
        if (QFileInfo::exists(path) && (prefs.value(key + "digest").toByteArray() != model.sha ||
                                       QFileInfo(path).isSymLink() || !QFile::remove(path))) return false;
    } else if (linkedToo) {
        const auto path = resolve(model.id).path;
        if (path.isEmpty() || !housed(model) || !QFile::remove(path)) return false;
    }
    prefs.remove(key.chopped(1));
    return true;
}

void TranscriptionModels::remove(const QString &id) { drop(id, false); }

void TranscriptionModels::erase(const QString &id) { drop(id, true); }

void TranscriptionModels::drop(const QString &id, bool linkedToo) {
    const auto *model = find(id);
    if (busy() || !model || locked(id)) return;
    active = id;
    stop(discard(*model, linkedToo) ? QString() : tr("Couldn’t remove this model. Check its permissions and try again."));
}

void TranscriptionModels::update(const QString &id) {
    const auto *old = find(id), *next = catalog.latest(id);
    if (busy() || !old || old == next || locked(id) || installed(*next)) return;
    replacing = id;
    queue = {next->id};
    nextDownload();
}

void TranscriptionModels::finishUpdate() {
    const auto &old = *find(replacing);
    if (choice == old.id) {
        const auto role = roleOf(catalog.latest(old.id)->id);
        choice = role.isEmpty() ? catalog.latest(old.id)->id : role;
        QSettings().setValue(catalog.area + "/choice", choice);
    }
    // Delete only the exact file Player downloaded. Anything else stays in
    // the list, where the user can remove it.
    if (managed(old) && resolve(old.id).current() && !locked(old.id)) discard(old);
}

double TranscriptionModels::progress() const {
    const auto *model = find(active);
    return part && model ? double(part->pos()) / model->bytes : -1;
}

void TranscriptionModels::download(const QString &id, bool enhanced) {
    if (busy() || !find(id)) return;
    download(missing(id, enhanced).value("ids").toStringList());
}

void TranscriptionModels::download(const QStringList &ids) {
    if (busy()) return;
    for (const auto &id : ids) if (!find(id)) return;
    queue = ids;
    if (!queue.isEmpty()) nextDownload();
}

void TranscriptionModels::nextDownload() {
    if (queue.isEmpty()) {
        if (!replacing.isEmpty()) finishUpdate();
        stop();
        return;
    }
    active = queue.takeFirst();
    const auto &model = *find(active);
    if (inUse.contains(active)) { stop(tr("Wait until Player finishes using this model.")); return; }
    if (QFileInfo::exists(managedPath(model))) {
        stop(tr("A file already exists for %1. Remove the previous download or link the file in Settings.").arg(model.name));
        return;
    }
    if (!QDir().mkpath(directory)) { stop(tr("Couldn’t create the model folder.")); return; }
    const QStorageInfo volume(directory);
    if (volume.isValid() && volume.bytesAvailable() >= 0 && volume.bytesAvailable() < model.bytes) {
        stop(tr("Free at least %1 on this disk and try again.").arg(sizeLabel(model.bytes)));
        return;
    }
    // In the model folder, so that a finished download only has to be renamed.
    staging = std::make_unique<JobFolder>(QDir(directory).filePath(".player-model-XXXXXX"));
    part = std::make_unique<QTemporaryFile>(staging->filePath("XXXXXX"));
    if (!staging->isValid() || !part->open()) { stop(tr("Couldn’t write to the model folder.")); return; }
    message = tr("Downloading %1…").arg(model.name);
    failure.clear();
    directions.clear();
    hash.reset();
    QNetworkRequest request(model.url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(60000);
    reply = network.get(request);
    reply->setReadBufferSize(512 * 1024);
    connect(reply, &QNetworkReply::readyRead, this, &TranscriptionModels::receive);
    connect(reply, &QNetworkReply::finished, this, [this] {
        receive();
        if (!reply) return;
        auto *result = reply;
        reply = nullptr;
        result->deleteLater();
        const auto &m = *find(active);
        const int status = result->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status == 404) {
            stop(tr("This download isn’t available for this version of Player. If you have the file, choose “Already downloaded?”."),
                 tr("This download isn’t available for this version of Player. If you have the file, choose “Already downloaded?” in Settings → Subtitles."));
            return;
        }
        if (result->error() || status != 200) {
            stop(tr("Download interrupted. Check your connection and retry."));
            return;
        }
        if (!part->flush() || part->size() != m.bytes || hash.result().toHex() != m.sha) {
            stop(tr("This download failed verification. Try downloading it again."));
            return;
        }
        const QString path = managedPath(m);
        part->close();
        if (!part->rename(path)) {
            stop(tr("Couldn’t install this model. Check the model folder or link the existing file."));
            return;
        }
        part->setAutoRemove(false);
        part.reset();
        staging.reset();
        remember(active, {path, m.sha, stampFor(path)}, false);
        nextDownload();
    });
    notify();
    emit transferred();
}

void TranscriptionModels::receive() {
    const auto bytes = reply->readAll();
    if (bytes.isEmpty()) return;
    if (part->pos() + bytes.size() > find(active)->bytes || part->write(bytes) != bytes.size()) {
        stop(tr("Couldn’t save this download. Check free space and retry."));
        return;
    }
    hash.addData(bytes);
    emit transferred();
}
