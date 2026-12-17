#include "AudioPreviews.h"
#include "../AudioThumbnail.h"
#include "../MediaTypes.h"
#include <QBuffer>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QSaveFile>
#include <QtEndian>

namespace {
// GLib ignores the compressed text that Qt writes for long values, so add the chunk here.
QByteArray textChunk(const QByteArray &key, const QByteArray &value) {
    const auto body = "tEXt" + key + '\0' + value;
    quint32 crc = 0xffffffff;
    for (const uchar byte : body) {
        crc ^= byte;
        for (int bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ (crc & 1 ? 0xedb88320 : 0);
    }
    const auto number = [](quint32 value) {
        value = qToBigEndian(value);
        return QByteArray(reinterpret_cast<const char *>(&value), 4);
    };
    return number(quint32(body.size() - 4)) + body + number(~crc);
}
}

AudioPreviews::AudioPreviews(QString cache) : cache(std::move(cache)) {
    pool.setMaxThreadCount(1);
    pool.setThreadPriority(QThread::LowestPriority);
}

AudioPreviews::~AudioPreviews() {
    stopped = true;
    pool.waitForDone();
}

// Files are found by the MD5 of their URI, so this must match GLib's escaping exactly.
QByteArray AudioPreviews::uri(const QString &path) {
    return "file://" + QFile::encodeName(path).toPercentEncoding("!$&'()*+,/:=@");
}

void AudioPreviews::add(const QString &folder) {
    if (folders.contains(folder)) return;
    folders.insert(folder);
    pool.start([this, folder] {
        QDirIterator files(folder, QDir::Files | QDir::Readable);
        while (!stopped && files.hasNext()) {
            files.next();
            if (audioSuffixes().contains(files.fileInfo().suffix().toLower())) draw(files.filePath());
        }
    });
}

void AudioPreviews::draw(const QString &path) const {
    const auto location = uri(path);
    const auto modified = QByteArray::number(QFileInfo(path).lastModified().toSecsSinceEpoch());
    const auto name = QString::fromLatin1(QCryptographicHash::hash(location, QCryptographicHash::Md5).toHex()) + ".png";
    // Keep a current preview from any thumbnailer.
    for (const auto *size : {"normal", "large", "x-large", "xx-large"}) {
        QFile existing(cache + "/thumbnails/" + size + "/" + name);
        if (!QFileInfo(existing).isFile() || !existing.open(QIODevice::ReadOnly)) continue;
        const auto data = existing.read(16 * 1024 * 1024);
        if (data.contains(textChunk("Thumb::MTime", modified)) && !QImage::fromData(data, "PNG").isNull()) return;
    }
    QFile source(path);
    if (!source.open(QIODevice::ReadOnly)) return;
    const auto image = audioThumbnail(source, 256);
    QByteArray png;
    QBuffer buffer(&png);
    if (image.isNull() || !buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, "PNG")) return;
    constexpr int header = 33; // The signature and IHDR, which always come first.
    png.insert(header, textChunk("Thumb::URI", location) + textChunk("Thumb::MTime", modified));
    const auto folder = cache + "/thumbnails/large";
    for (const auto &dir : {cache + "/thumbnails", folder})
        if (!QFileInfo::exists(dir) && QDir().mkpath(dir))
            QFile::setPermissions(dir, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    // QSaveFile writes through a link, which could lead to any file.
    const auto file = folder + "/" + name;
    if (QFileInfo(file).isSymLink() && !QFile::remove(file)) return;
    QSaveFile output(file);
    if (output.open(QIODevice::WriteOnly) && output.setPermissions(QFile::ReadOwner | QFile::WriteOwner)
        && output.write(png) == png.size()) output.commit();
}
