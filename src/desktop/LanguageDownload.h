#pragma once
#include "LanguageDetector.h"
#include "TranscriptionModels.h"
#include <memory>

// The language detector, once someone has downloaded it. It's read when it's first needed.
class LanguageDownload final {
public:
    explicit LanguageDownload(const TranscriptionModels &models) : models(models) {}
    // Nothing if it isn't there or can't be used. Player then goes by what the tracks say.
    const LanguageDetector *detector();
    // A file from an archive made with tar, or nothing.
    static QByteArray unpack(const QByteArray &archive, const QByteArray &name);
private:
    const TranscriptionModels &models;
    std::unique_ptr<LanguageDetector> loaded;
    QString read;
};
