#include "LanguageDownload.h"
#include "SimulatedHelper.h"
#include <QCoreApplication>
#include <QSettings>
#include <QTemporaryDir>
#include <cmath>

namespace {
template<typename Number> void put(QByteArray &file, Number value) { file.append(reinterpret_cast<const char *>(&value), sizeof value); }

void entry(QByteArray &file, const char *text, bool label) {
    file.append(text).append('\0');
    put<qint64>(file, 1);
    put<qint8>(file, label);
}

// Rows of a list that stores each vector as one of 256.
void pieces(QByteArray &file, int width, std::vector<float> values) {
    for (const int number : {width, 1, width, width}) put<qint32>(file, number);
    values.resize(size_t(width) * 256);
    for (const float value : values) put(file, value);
}

// The smallest model with everything Player reads: one word, one piece of a word, two languages.
QByteArray tiny() {
    QByteArray file;
    for (const int number : {793712314, 12, 2, 5, 1, 1, 5, 1, 3, 3, 100000, 2, 3, 100}) put<qint32>(file, number);
    put<double>(file, 0);
    for (const int number : {3, 1, 2}) put<qint32>(file, number);
    put<qint64>(file, 1);
    put<qint64>(file, 1);
    entry(file, "hola", false);
    entry(file, "__label__en", true);
    entry(file, "__label__es", true);
    // "<é", which starts any word with an é. fastText hashes its bytes as signed numbers.
    put<qint32>(file, 36627);
    put<qint32>(file, 0);
    put<quint8>(file, 1);
    put<quint8>(file, 1);
    put<qint64>(file, 2);
    put<qint64>(file, 2);
    put<qint32>(file, 2);
    file.append('\0').append('\1');
    pieces(file, 2, {1, 0, 0, 1});
    file.append('\1').append('\0');
    pieces(file, 1, {1, 2});
    put<quint8>(file, 0);
    put<qint64>(file, 2);
    put<qint64>(file, 2);
    for (const float value : {0.f, 1.f, 1.f, 0.f}) put(file, value);
    return file;
}

// One file as tar stores it.
QByteArray packed(const QByteArray &name, const QByteArray &data) {
    QByteArray header(512, '\0');
    header.replace(0, name.size(), name);
    const auto size = QByteArray::number(data.size(), 8).rightJustified(11, '0');
    header.replace(124, size.size(), size);
    return header + data + QByteArray((512 - data.size() % 512) % 512, '\0');
}

bool nearly(float value, double expected) { return std::abs(value - expected) < 1e-4; }
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);

    // The model: a known word, a known piece of a word, both, and neither.
    LanguageModel model;
    const auto file = tiny();
    CHECK(model.load(file) && model.languages() == QStringList({"en", "es"}));
    const auto word = model.rate("  Hola "), piece = model.rate(u8"élan"), both = model.rate(u8"HOLA É");
    CHECK(word.size() == 2 && nearly(word[1], std::exp(2) / (1 + std::exp(2))) && nearly(word[0] + word[1], 1));
    CHECK(piece.size() == 2 && nearly(piece[0], std::exp(1) / (1 + std::exp(1))));
    CHECK(both.size() == 2 && nearly(both[1], std::exp(1) / (std::exp(.5) + std::exp(1))));
    CHECK(model.rate("xyz").empty() && model.rate("").empty());
    // A damaged file is refused, and nothing of it is kept.
    for (qsizetype size = 0; size < file.size(); size += size < 200 ? 1 : 97) CHECK(!model.load(file.left(size)) && model.empty());
    CHECK(!model.load(file + 'x') && model.rate("hola").empty());
    LanguageDetector none;
    CHECK(!none.ready() && none.detect({"hola"}).isEmpty() && none.each({"hola", "hola"}) == QStringList({"", ""}));
    CHECK(!none.load(file.left(90), {}) && !none.ready());

    // The rule, with stand-ins for both detectors. A line's language is its first word.
    const QStringList codes{"da", "en", "no"};
    QString named;
    int asked = 0;
    const auto rate = [&](const QString &line) {
        // Some lines fit two languages.
        if (line.startsWith("begge")) return std::vector<float>{.75f, .01f, .2f};
        std::vector<float> shares{.01f, .01f, .01f};
        const auto index = codes.indexOf(line.section(' ', 0, 0).toLower());
        if (index < 0) return line.isEmpty() ? std::vector<float>{} : std::vector<float>{.4f, .3f, .3f};
        shares[size_t(index)] = .97f;
        return shares;
    };
    const LanguageDetector detector(codes, rate, [&](const QString &text) {
        ++asked;
        return named == "first" ? text.section(' ', 0, 0) : named;
    });
    const QStringList film(12, "<i>- no jeg vet ikke</i>");
    named = "no";
    CHECK(detector.detect(film) == "no" && asked == 1);
    // The detectors don't agree, or one of them doesn't know.
    named = "da";
    CHECK(detector.detect(film).isEmpty());
    named.clear();
    CHECK(detector.detect(film).isEmpty());
    // Too little text, or only names.
    named = "no";
    asked = 0;
    CHECK(detector.detect(film.mid(0, 3)).isEmpty() && detector.detect({}).isEmpty());
    CHECK(detector.detect(QStringList(80, "No Anders Berg Oslo!")).isEmpty() && detector.detect(QStringList(80, "123 ...")).isEmpty() && !asked);
    // Languages without capitals or spaces have enough text too.
    named = "da";
    CHECK(detector.detect(QStringList(12, u8"これは字幕の長い文章ですからね")) == "da");
    CHECK(detector.detect(QStringList(12, u8"هذا نص قصير")) == "da");

    // A scene in another language, and one line that only looks like it.
    named = "first";
    QStringList mixed(10, "no jeg vet ikke hva du mener med det");
    mixed << QStringList(4, "en I really don't know what you mean") << QStringList(10, "no jeg vet ikke hva du mener med det") << "en oh"
          << QStringList(5, "no jeg vet ikke hva du mener med det");
    const auto found = detector.each(mixed);
    CHECK(found.size() == mixed.size() && found.count("en") == 4 && found.mid(10, 4) == QStringList(4, "en") && found[24] == "no");
    // A short scene, and a longer one that fits the main language too.
    const QStringList main(10, "no jeg vet ikke hva du mener med det");
    CHECK(detector.each(main + QStringList(2, "en really yes") + main) == QStringList(22, "no"));
    CHECK(detector.each(main + QStringList(2, "en really yes I do know that") + main).count("en") == 2);
    CHECK(detector.each(main + QStringList(6, "begge to er det samme her") + main) == QStringList(26, "no"));
    // The detectors have to agree on every language.
    named = "da";
    CHECK(detector.each(film) == QStringList(12, ""));
    named.clear();
    CHECK(detector.each(film) == QStringList(12, ""));
    CHECK(detector.each({}).isEmpty() && detector.each({"", ""}) == QStringList({"", ""}));

    // The download holds several files.
    const auto archive = packed("first.txt", QByteArray(700, 'a')) + packed("empty.txt", "") + packed("second.bin", "tables") + QByteArray(1024, '\0');
    CHECK(LanguageDownload::unpack(archive, "first.txt") == QByteArray(700, 'a') && LanguageDownload::unpack(archive, "second.bin") == "tables");
    CHECK(LanguageDownload::unpack(archive, "third.txt").isEmpty() && LanguageDownload::unpack({}, "first.txt").isEmpty());
    for (qsizetype size = 0; size < archive.size(); size += 61) LanguageDownload::unpack(archive.left(size), "second.bin");
    CHECK(LanguageDownload::unpack(archive.left(900), "first.txt").isEmpty());
    auto broken = archive;
    broken.replace(124, 11, "77777777777");
    CHECK(LanguageDownload::unpack(broken, "first.txt").isEmpty() && LanguageDownload::unpack(broken, "second.bin").isEmpty());

    QTemporaryDir dir;
    CHECK(dir.isValid());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path());
    QCoreApplication::setOrganizationName("test");
    QNetworkAccessManager network;
    // A file with the right checksum that no detector can read.
    {
        const auto useless = dir.filePath("player-languages.tar");
        CHECK(writeFile(useless, archive));
        auto catalog = ModelCatalog::languages();
        catalog.models[0].bytes = archive.size();
        catalog.models[0].sha = QCryptographicHash::hash(archive, QCryptographicHash::Sha256).toHex();
        TranscriptionModels models(network, dir.filePath("models"), {}, catalog);
        LanguageDownload download(models);
        CHECK(!download.detector());
        models.link("detector", QUrl::fromLocalFile(useless));
        CHECK(!models.resolve("detector").path.isEmpty() && !download.detector());
        models.remove("detector");
    }

    // The published file, when it's here.
    const auto published = qEnvironmentVariable("PLAYER_LANGUAGE_FILE");
    if (published.isEmpty()) return 0;
    TranscriptionModels models(network, dir.filePath("models"), {}, ModelCatalog::languages());
    LanguageDownload download(models);
    models.link("detector", QUrl::fromLocalFile(published));
    CHECK(models.error().isEmpty() && download.detector() && download.detector() == download.detector());
    const auto &real = *download.detector();
    const QStringList spanish{u8"¿Has cerrado la puerta del faro?", u8"No me acuerdo, pero creo que sí.", "Entonces vamos a esperar aquí hasta mañana.",
        u8"Mi hermano dice que la marea sube muy rápido.", "Tenemos que volver antes de que sea de noche."};
    const QStringList english{"Did you close the door of the lighthouse?", "I can't remember, but I think so.", "Then we'll wait here until tomorrow.",
        "My brother says the tide comes in very fast.", "We have to go back before it gets dark."};
    CHECK(real.detect(spanish) == "es" && real.detect(english) == "en");
    CHECK(real.detect({"Tom!", "Mary?", "Tom Baker.", "Oh!"}).isEmpty());
    CHECK(real.each(spanish + english + spanish) == QStringList(5, "es") + QStringList(5, "en") + QStringList(5, "es"));
    // Removing it takes effect right away.
    models.remove("detector");
    CHECK(!download.detector());
    return 0;
}
