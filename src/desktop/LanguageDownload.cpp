#include "LanguageDownload.h"
#include <QCryptographicHash>

QByteArray LanguageDownload::unpack(const QByteArray &archive, const QByteArray &name) {
    // A header names the file and gives its size in octal. The contents follow, filled up to whole blocks.
    constexpr qsizetype block = 512;
    for (qsizetype at = 0; at + block <= archive.size();) {
        const auto header = archive.mid(at, block);
        const QByteArray entry(header.left(100).constData());
        bool valid = false;
        const auto size = QByteArray(header.mid(124, 12).constData()).trimmed().toLongLong(&valid, 8);
        at += block;
        if (entry.isEmpty() || !valid || size < 0 || size > archive.size() - at) return {};
        if (entry == name) return archive.mid(at, size);
        at += (size + block - 1) / block * block;
    }
    return {};
}

const LanguageDetector *LanguageDownload::detector() {
    const auto file = models.resolve(models.preferred());
    if (file.path.isEmpty()) {
        loaded.reset();
        read.clear();
        return nullptr;
    }
    const auto version = file.path + '\n' + file.stamp;
    if (version != read) {
        read = version;
        // Only one detector can have the tables at a time.
        loaded.reset();
        loaded = std::make_unique<LanguageDetector>();
        QFile input(file.path);
        const auto data = input.open(QFile::ReadOnly) ? input.readAll() : QByteArray();
        // The file could have changed without its size and date.
        if (QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex() != file.sha ||
            !loaded->load(unpack(data, "player-languages.ftz"), unpack(data, "cld2-languages.bin"))) loaded.reset();
    }
    return loaded.get();
}
