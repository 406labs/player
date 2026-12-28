#include "ModelCatalog.h"
#include <QCoreApplication>

namespace {
QString text(const char *source) { return QCoreApplication::translate("ModelCatalog", source); }

// Peak memory in megabytes on Apple’s graphics processor and on the main
// processor, which needs more.
constexpr qint64 peak(qint64 metal, qint64 cpu) {
#if defined(Q_OS_MACOS) && defined(Q_PROCESSOR_ARM)
    Q_UNUSED(cpu)
    return metal * 1000000;
#else
    Q_UNUSED(metal)
    return cpu * 1000000;
#endif
}
}

const ModelCatalog::Model *ModelCatalog::find(const QString &id) const {
    for (const auto &model : models)
        if (model.id == id) return &model;
    return nullptr;
}

const ModelCatalog::Model *ModelCatalog::latest(const QString &id) const {
    const auto *model = find(id);
    while (model && !model->replacedBy.isEmpty()) model = find(model->replacedBy);
    return model;
}

ModelCatalog ModelCatalog::speech() {
    // Multilingual GGML weights and the Silero VAD (both MIT). Pin the
    // upstream revision as well as the length and digest of each LFS object.
    const QString source = "https://huggingface.co/ggerganov/whisper.cpp/resolve/5359861c739e955e79d9a303bcbc70fb988958b1/";
    // How much likelier a new speaker has to be than the same one going on.
    // Base and Small expect a dash after almost any sentence.
    const QJsonObject cautious{{"speakerMargin", 4}}, confident{{"speakerMargin", 1}};
    Model base{"base", "Base Q5", text("Fastest, for rough captions."), QUrl(source + "ggml-base-q5_1.bin"), 59707625,
               "422f1ae452ade6f30a004d7e5c6a43195e4433bc370bf23fac9cc591f01a8898", "base", cautious, {"yue"}};
    Model small{"small", "Small Q5", text("Uses less memory than Turbo, with more detail than Base."),
                QUrl(source + "ggml-small-q5_1.bin"), 190085487,
                "ae85e4a935d7a567bd102fe55afc16bb595bdb618e11b2fc7591bc08120411bb", "small", cautious, {"yue"}};
    Model turbo{"turbo", "Large v3 Turbo Q5", text("Recommended balance of speed and accuracy."),
                QUrl(source + "ggml-large-v3-turbo-q5_0.bin"), 574041195,
                "394221709cd5ad1f40c46e6031ca61bce88931e6e088c188294c6d5a55ffa7e2", "turbo", confident};
    Model large{"large-q5", "Large v3 Q5", text("A third of the size of full Large v3 and half the memory. Slower than Turbo."),
                QUrl(source + "ggml-large-v3-q5_0.bin"), 1081140203,
                "d75795ecff3f83b5faa89d1900604ad8c780abd5739fae406de19f23ecd98ad1", "large", confident};
    Model full{"large", "Large v3", text("Full size. Slower and more memory intensive. Results vary by language."),
               QUrl(source + "ggml-large-v3.bin"), 3095033483LL,
               "64d182b440b98d5203c4f9bd541544d84c605196c4f7b845dfa11fb23594d1e2", "large", confident};
    full.replacedBy = large.id;
    base.memory = peak(400, 600);
    small.memory = peak(650, 900);
    turbo.memory = peak(1000, 1500);
    large.memory = peak(2200, 2600);
    full.memory = peak(4300, 4800);
    Model silero{"silero", "Silero v6.2.0", text("Checks that repeated lines are really speech, in the extra pass."),
                 QUrl("https://huggingface.co/ggml-org/whisper-vad/resolve/9ffd54a1e1ee413ddf265af9913beaf518d1639b/ggml-silero-v6.2.0.bin"),
                 885098, "2aa269b785eeb53a82983a20501ddf7c1d9c48e33ab63a41391ac6c9f7fb6987", "silero"};
    silero.detector = silero.exact = true;
    return {"transcription", {base, small, turbo, large, full, silero}, turbo.id, small.id};
}

ModelCatalog ModelCatalog::translation() {
    // The wording and chat markers this model was tested with. %1 is the
    // source language and a space, or nothing. %2 is the target language and
    // %3 the numbered lines.
    const QJsonObject prompts{
        {"open", "<|im_start|>user\n"},
        {"close", "<|im_end|>\n<|im_start|>assistant\n<think>\n\n</think>\n\n"},
        {"lines", "Translate these %1movie subtitles into %2.\n\n[Source]\n{%3}\n\n[Constraints]\n"
                  "1. [Hard Constraint] Preserve the JSON object, all keys, and their order. Each entry is one subtitle. "
                  "Translate only its value. Keep every translation under its original key.\n"
                  "2. [Note] Use short, natural spoken dialogue. Use neighbouring lines for context. Retain names.\n\n"
                  "Return only the translated JSON object."},
        {"line", "Translate this %1film subtitle into %2. Output only the translated dialogue "
                 "without any explanation.\n\n%3"},
        {"retry", "Translate to %2 and give only the result:\n%3"}};
    Model index{"index", "Index Translate 2B",
                text("Translates text subtitles on this computer. Quality varies by language."),
                QUrl("https://huggingface.co/IndexTeam/Index-Translate-2B-GGUF/resolve/"
                     "3a0eca6ce931d88d00614d427ab3ed8ff0743902/Index-Translate-2B.Q4_K_M.gguf"), 1312164352,
                "044b313d29342bd3b2c77cbb64023ca0d209bd9b3247763f9d162767ef2d746a", "index", prompts};
    index.exact = true;
    index.memory = peak(1500, 2800);
    return {"translation", {index}, index.id, {}};
}

ModelCatalog ModelCatalog::languages() {
    // Every release brings the file that belongs to it, so a version of Player never meets one
    // it doesn't know. See language/LICENSE.txt for what's in it.
    Model detector{"detector", text("Language detector"), text("Reads subtitles to find out which language they’re in."),
                   QUrl("https://github.com/406labs/player/releases/download/v" PLAYER_QT_VERSION "/player-languages.tar"), 2549760,
                   "71bae6a857dae97eb4dcbfec528ac280f9597313de73a274418e63efd112cca3", {}};
    detector.exact = true;
    return {"languages", {detector}, detector.id, {}};
}
