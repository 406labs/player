#include "TranscriptionModels.h"
#include "WhisperProcess.h"
#include "translation/TranslationModel.h"
#include <QDateTime>
#include <QFileInfo>
#include <QNetworkReply>
#include <QSettings>
#include <QStandardPaths>
#include <QStorageInfo>
#include <utility>

namespace {
QString group(const QString &id) {
    return (id == TranslationModel::id ? "translation/models/" : "transcription/models/") + id + "/";
}

QString stampFor(const QString &path) {
    const QFileInfo info(path);
    if (!info.isFile() || !info.isReadable() || info.size() <= 0) return {};
    return QString::number(info.size()) + ":" + QString::number(info.lastModified().toMSecsSinceEpoch());
}

QString sizeLabel(qint64 bytes) {
    return QLocale().formattedDataSize(bytes, bytes < 1000000 ? 0 : 1, QLocale::DataSizeSIFormat);
}
}

QList<TranscriptionModels::Model> TranscriptionModels::catalog() {
    // Multilingual GGML weights and the Silero VAD (both MIT). Pin the
    // upstream revision as well as the length and digest of each LFS object.
    const QString source = "https://huggingface.co/ggerganov/whisper.cpp/resolve/5359861c739e955e79d9a303bcbc70fb988958b1/";
    return {
        {"base", "Base Q5", tr("Fastest, for rough captions."), QUrl(source + "ggml-base-q5_1.bin"), 59707625,
         "422f1ae452ade6f30a004d7e5c6a43195e4433bc370bf23fac9cc591f01a8898"},
        {"small", "Small Q5", tr("Uses less memory than Turbo, with more detail than Base."),
         QUrl(source + "ggml-small-q5_1.bin"), 190085487,
         "ae85e4a935d7a567bd102fe55afc16bb595bdb618e11b2fc7591bc08120411bb"},
        {"turbo", "Large v3 Turbo Q5", tr("Recommended balance of speed and accuracy."),
         QUrl(source + "ggml-large-v3-turbo-q5_0.bin"), 574041195,
         "394221709cd5ad1f40c46e6031ca61bce88931e6e088c188294c6d5a55ffa7e2"},
        {"large", "Large v3", tr("Full size. Slower and more memory intensive. Results vary by language."),
         QUrl(source + "ggml-large-v3.bin"), 3095033483LL,
         "64d182b440b98d5203c4f9bd541544d84c605196c4f7b845dfa11fb23594d1e2"},
        {"silero", "Silero v6.2.0", tr("Checks repeated lines for speech in Enhanced mode."),
         QUrl("https://huggingface.co/ggml-org/whisper-vad/resolve/9ffd54a1e1ee413ddf265af9913beaf518d1639b/ggml-silero-v6.2.0.bin"),
         885098, "2aa269b785eeb53a82983a20501ddf7c1d9c48e33ab63a41391ac6c9f7fb6987"}
    };
}

QList<TranscriptionModels::Model> TranscriptionModels::translationCatalog() {
    return {{TranslationModel::id, "Index Translate 2B · Q4_K_M",
             tr("Translates text subtitles on this computer. Quality varies by language."),
             QUrl(TranslationModel::url), TranslationModel::bytes, TranslationModel::digest}};
}

TranscriptionModels::TranscriptionModels(QNetworkAccessManager &network, QString directory, QString helper,
                                         QList<Model> models)
    : network(network),
      directory(directory.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/Models" : directory),
      helper(helper.isEmpty() ? WhisperProtocol::executable() : helper), models(std::move(models)) {
    selection = QSettings().value("transcription/preferred").toString();
    if (find(TranslationModel::id)) selection = TranslationModel::id;
    else if (!find(selection) || selection == "silero") selection = "turbo";
}

TranscriptionModels::~TranscriptionModels() { stop(); }

const TranscriptionModels::Model *TranscriptionModels::find(const QString &id) const {
    for (const auto &model : models)
        if (model.id == id) return &model;
    return nullptr;
}

QString TranscriptionModels::managedPath(const Model &model) const {
    const auto suffix = model.id == TranslationModel::id ? ".gguf" : ".bin";
    return QDir(directory).filePath(model.id + "-" + QString::fromLatin1(model.sha.left(12)) + suffix);
}

bool TranscriptionModels::File::current() const {
    return !path.isEmpty() && !stamp.isEmpty() && stamp == stampFor(path);
}

TranscriptionModels::File TranscriptionModels::resolve(const QString &id) const {
    const auto *model = find(id);
    if (!model) return {};
    const auto key = group(id);
    QSettings prefs;
    const auto linked = prefs.value(key + "link").toString();
    File file{linked.isEmpty() ? managedPath(*model) : linked, prefs.value(key + "digest").toByteArray(),
              prefs.value(key + "stamp").toString()};
    const bool exact = linked.isEmpty() || id == "silero" || id == TranslationModel::id;
    if (!file.current() || file.sha.size() != 64 || (exact && model->sha != file.sha)) return {};
    return file;
}

void TranscriptionModels::remember(const QString &id, const File &file, bool linked) {
    QSettings prefs;
    const auto key = group(id);
    if (linked) prefs.setValue(key + "link", file.path);
    else prefs.remove(key + "link");
    prefs.setValue(key + "stamp", file.stamp);
    prefs.setValue(key + "digest", file.sha);
}

void TranscriptionModels::setPreferred(const QString &id) {
    if (id == selection || !find(id) || id == "silero") return;
    selection = id;
    QSettings().setValue("transcription/preferred", selection);
    emit preferredChanged();
    emit changed();
}

void TranscriptionModels::setInUse(const QString &model, bool enhanced) {
    inUse.clear();
    if (!model.isEmpty()) inUse.append(model);
    if (enhanced) inUse.append("silero");
    emit changed();
}

void TranscriptionModels::refresh() { emit changed(); }

QVariantList TranscriptionModels::items() const {
    QVariantList list;
    QSettings prefs;
    for (const auto &m : models) {
        const auto linked = prefs.value(group(m.id) + "link").toString();
        const auto file = resolve(m.id);
        const bool ready = !file.path.isEmpty();
        const bool managed = linked.isEmpty() && prefs.value(group(m.id) + "digest").toByteArray() == m.sha &&
                             QFileInfo::exists(managedPath(m));
        // An existing upstream file is only a candidate until the helper verifies it.
        QUrl candidate;
        if (m.id == TranslationModel::id && !ready && !managed && linked.isEmpty()) {
            const QFileInfo existing(QDir(directory), m.url.fileName());
            if (existing.isFile() && existing.size() == m.bytes)
                candidate = QUrl::fromLocalFile(existing.absoluteFilePath());
        }
        QString availability;
        if (ready && !linked.isEmpty())
            availability = file.sha == m.sha ? tr("Linked · Matches Player’s download") : tr("Linked · Compatible variant");
        else if (ready) availability = tr("Downloaded");
        else if (!linked.isEmpty()) availability = tr("Missing or changed. Link again.");
        else if (managed) availability = tr("Changed. Remove before downloading again.");
        else if (candidate.isValid()) availability = tr("Found a local file. Verify it to use it.");
        else availability = tr("Available to download");
        const auto bytes = ready && file.sha != m.sha ? QFileInfo(file.path).size() : m.bytes;
        list.append(QVariantMap{{"id", m.id}, {"name", m.name}, {"detail", m.detail}, {"size", sizeLabel(bytes)},
                                {"candidate", candidate}, {"ready", ready}, {"managed", managed}, {"link", linked}, {"availability", availability},
                                {"inUse", inUse.contains(m.id)}, {"detector", m.id == "silero"}});
    }
    return list;
}

QVariantMap TranscriptionModels::missing(const QString &id, bool enhanced) const {
    qint64 bytes = 0;
    QStringList names, ids;
    if (!find(id)) return {};
    for (const auto &m : models) {
        if (m.id != id && !(enhanced && m.id == "silero")) continue;
        if (!resolve(m.id).path.isEmpty()) continue;
        names.append(m.name + " (" + sizeLabel(m.bytes) + ")");
        ids.append(m.id);
        bytes += m.bytes;
    }
    return {{"bytes", bytes}, {"size", sizeLabel(bytes)}, {"names", names}, {"ids", ids}};
}

void TranscriptionModels::stop(const QString &reason) {
    if (reply) {
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
        reply = nullptr;
    }
    WhisperProtocol::reap(std::exchange(probe, nullptr), this);
    part.reset();
    failed = reason.isEmpty() ? QString() : active;
    active.clear();
    queue.clear();
    message.clear();
    failure = reason;
    emit changed();
    emit transferred();
}

void TranscriptionModels::cancel() { stop(); }

void TranscriptionModels::link(const QString &id, const QUrl &url) {
    const auto *model = find(id);
    if (busy() || !model || inUse.contains(id) || !url.isLocalFile()) return;
    active = id;
    const QString path = QFileInfo(url.toLocalFile()).absoluteFilePath();
    const auto stamp = stampFor(path);
    if (stamp.isEmpty()) { stop(tr("Choose a readable model file.")); return; }
    if (!resolve(id).path.isEmpty() && QSettings().value(group(id) + "link").toString().isEmpty()) {
        stop(tr("Remove the downloaded model before linking a different file."));
        return;
    }
    message = tr("Checking %1…").arg(model->name);
    failure.clear();
    probe = new WhisperProcess(this);
    connect(probe, &WhisperProcess::complete, this, [this, model, path, stamp](const QString &error) {
        const auto &result = probe->events;
        const auto *detected = find(result.family);
        if (error == "missing") stop(tr("The model helper is missing. Reinstall Player and try again."));
        else if (model->id == TranslationModel::id &&
                 (!error.isEmpty() || result.digest != model->sha || stamp != stampFor(path)))
            stop(tr("Choose the original %1 file. Player couldn’t verify this copy.").arg(model->url.fileName()));
        else if (model->id == "silero" && (error == "changed" || (error.isEmpty() && result.digest != model->sha)))
            stop(tr("Choose the %1 speech detector file (%2).").arg(model->name, model->url.fileName()));
        else if (!error.isEmpty() || !detected || result.digest.size() != 64 || stamp != stampFor(path))
            stop(tr("This file couldn’t be verified. Choose a compatible %1 GGML file.").arg(model->name));
        else if (detected != model)
            stop(tr("This file belongs under %1. Choose a file for %2.").arg(detected->name, model->name));
        else {
            remember(model->id, {path, result.digest, stamp}, true);
            stop();
        }
    });
    QJsonObject request{{"action", "probe"}, {"model", path}};
    if (id == "silero") {
        request["detector"] = true;
        request["digest"] = QString::fromLatin1(model->sha);
    }
    probe->run(helper, request);
    emit changed();
    emit transferred();
}

void TranscriptionModels::remove(const QString &id) {
    const auto *model = find(id);
    if (busy() || !model || inUse.contains(id)) return;
    active = id;
    QSettings prefs;
    const auto key = group(id);
    if (prefs.value(key + "link").toString().isEmpty()) {
        const auto path = managedPath(*model);
        if (QFileInfo::exists(path) && (prefs.value(key + "digest").toByteArray() != model->sha ||
                                       QFileInfo(path).isSymLink() || !QFile::remove(path))) {
            stop(tr("Couldn’t remove this model. Check its permissions and try again."));
            return;
        }
    }
    prefs.remove(key.chopped(1));
    stop();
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
    part = std::make_unique<QTemporaryFile>(QDir(directory).filePath(".model-XXXXXX"));
    if (!part->open()) { stop(tr("Couldn’t write to the model folder.")); return; }
    message = tr("Downloading %1…").arg(model.name);
    failure.clear();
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
        if (result->error() || result->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200) {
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
        remember(active, {path, m.sha, stampFor(path)}, false);
        nextDownload();
    });
    emit changed();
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
