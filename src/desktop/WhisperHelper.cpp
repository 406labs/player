#include "WhisperProtocol.h"
#include "CpuBackend.h"
#include "TranscriptionLanguage.h"
#include "WhisperListener.h"

#include <ggml-backend.h>
#include <QCryptographicHash>
#include <QFile>
#include <QSaveFile>
#include <QtEndian>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <vector>

namespace {
void send(const QJsonObject &object) {
    const auto line = QJsonDocument(object).toJson(QJsonDocument::Compact) + '\n';
    std::fwrite(line.constData(), 1, size_t(line.size()), stdout);
    std::fflush(stdout);
}

int fail(const char *reason) {
    send({{"event", "error"}, {"reason", reason}});
    return 1;
}

// Support Unicode paths on Windows. whisper.cpp reads past EOF looking for
// another tensor header, but can also accept a short final tensor as valid.
struct ModelFile : QFile {
    using QFile::QFile;
    bool incomplete = false;

    whisper_model_loader loader() {
        return {this, [](void *data, void *buffer, size_t bytes) -> size_t {
            auto &file = *static_cast<ModelFile *>(data);
            const auto count = file.read(static_cast<char *>(buffer), qint64(bytes));
            if (count == qint64(bytes)) return bytes;
            if (count != 0 || bytes != sizeof(int32_t) || !file.atEnd()) file.incomplete = true;
            if (bytes == sizeof(int32_t)) std::memset(buffer, 0, bytes);
            return size_t(std::max<qint64>(0, count));
        }, [](void *data) { return static_cast<ModelFile *>(data)->atEnd(); }, [](void *) {}};
    }
};

struct Model {
    const char *family;
    int vocabulary, width, encoder, decoder, mels;
    whisper_alignment_heads_preset alignment;
};

// Read the GGML dimensions before choosing the alignment heads. English-only
// weights sharing the same network shape have a different vocabulary.
const Model *identify(QFile &file) {
    static constexpr Model models[] = {
        {"base", 51865, 512, 6, 6, 80, WHISPER_AHEADS_BASE},
        {"small", 51865, 768, 12, 12, 80, WHISPER_AHEADS_SMALL},
        {"turbo", 51866, 1280, 32, 4, 128, WHISPER_AHEADS_LARGE_V3_TURBO},
        {"large", 51866, 1280, 32, 32, 128, WHISPER_AHEADS_LARGE_V3},
    };
    const auto header = file.peek(48);
    if (header.size() != 48 || file.size() < 16 * 1024 * 1024) return nullptr;
    const auto field = [&](int i) { return qFromLittleEndian<qint32>(header.constData() + 4 * i); };
    if (field(0) != GGML_FILE_MAGIC || field(2) != 1500 || field(6) != 448) return nullptr;
    for (const auto &m : models)
        if (field(1) == m.vocabulary && field(3) == m.width && field(4) == m.width / 64 &&
            field(5) == m.encoder && field(7) == m.width && field(8) == m.width / 64 &&
            field(9) == m.decoder && field(10) == m.mels) return &m;
    return nullptr;
}

using Context = std::unique_ptr<whisper_context, decltype(&whisper_free)>;
using State = std::unique_ptr<whisper_state, decltype(&whisper_free_state)>;

bool loadSamples(std::vector<float> &samples) {
    QFile input("audio.pcm");
    if (!input.open(QFile::ReadOnly) || input.size() < 2 || input.size() % 2 ||
        input.size() / 2 > std::numeric_limits<int>::max() - 2 * WHISPER_SAMPLE_RATE * WHISPER_CHUNK_SIZE)
        return false;
    samples.resize(size_t(input.size() / 2));
    char buffer[65536];
    size_t offset = 0;
    while (offset < samples.size()) {
        const auto bytes = input.read(buffer, qint64(std::min(sizeof(buffer), 2 * (samples.size() - offset))));
        if (bytes <= 0 || bytes % 2) return false;
        for (int i = 0; i < bytes; i += 2)
            samples[offset++] = qFromLittleEndian<qint16>(buffer + i) / 32768.f;
    }
    return true;
}

using namespace TranscriptionCues;
using Detector = std::unique_ptr<whisper_vad_context, decltype(&whisper_vad_free)>;

Detector openDetector(const QJsonObject &job) {
    ModelFile file(job["detector"].toString());
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!file.open(QFile::ReadOnly) || !hash.addData(&file) || !file.seek(0) ||
        hash.result().toHex() != job["detectorDigest"].toString().toLatin1()) return {nullptr, whisper_vad_free};
    auto params = whisper_vad_default_context_params();
    params.n_threads = 3;
    params.use_gpu = false;
    auto loader = file.loader();
    Detector detector(whisper_vad_init_with_params(&loader, params), whisper_vad_free);
    if (file.incomplete) detector.reset();
    return detector;
}

Speech speechIn(whisper_vad_context *detector, const std::vector<float> &audio, int start, int end) {
    const auto from = std::min(size_t(start) * 16, audio.size());
    const auto to = std::min(size_t(end) * 16, audio.size());
    if (!detector || to <= from) return Speech::Unknown;
    auto params = whisper_vad_default_params();
    params.threshold = .4f;
    params.min_speech_duration_ms = 150;
    params.min_silence_duration_ms = 500;
    params.speech_pad_ms = 200;
    std::unique_ptr<whisper_vad_segments, decltype(&whisper_vad_free_segments)> found(
        whisper_vad_segments_from_samples(detector, params, audio.data() + from, int(to - from)), whisper_vad_free_segments);
    if (!found) return Speech::Unknown;
    return whisper_vad_segments_n_segments(found.get()) ? Speech::Present : Speech::Absent;
}

TranscriptionLanguage::Decision detect(whisper_context *context, const std::vector<float> &audio) {
    using namespace TranscriptionLanguage;
    State state(whisper_init_state(context), whisper_free_state);
    if (!state) return {};
    QList<Sample> votes;
    std::vector<float> scores(whisper_lang_max_id() + 1);
    for (int second : positions(int(audio.size() / WHISPER_SAMPLE_RATE))) {
        const int start = second * WHISPER_SAMPLE_RATE;
        const int length = std::min(WHISPER_CHUNK_SIZE * WHISPER_SAMPLE_RATE, int(audio.size()) - start);
        if (whisper_pcm_to_mel_with_state(context, state.get(), audio.data() + start, length, 4)) return {};
        const int id = whisper_lang_auto_detect_with_state(context, state.get(), 0, 4, scores.data());
        if (id < 0) return {};
        votes.append({QString::fromLatin1(whisper_lang_str(id)), scores[id]});
    }
    return decide(votes);
}

int decode(whisper_context *context, const std::vector<float> &audio, const QByteArray &language,
           int pass, int beam, Segments &lines) {
    State state(whisper_init_state(context), whisper_free_state);
    if (!state) return fail("backend");
    auto params = whisper_full_default_params(WHISPER_SAMPLING_BEAM_SEARCH);
    params.language = language.constData();
    params.translate = false;
    params.n_threads = 4;
    params.n_max_text_ctx = 0;
    params.temperature = 0;
    params.temperature_inc = .2f;
    params.greedy.best_of = 5;
    params.beam_search.beam_size = beam;
    params.progress_callback_user_data = &pass;
    params.print_progress = params.print_realtime = params.print_timestamps = false;
    params.progress_callback = [](whisper_context *, whisper_state *, int percent, void *data) {
        send({{"event", "progress"}, {"pass", *static_cast<int *>(data)}, {"percent", std::clamp(percent, 0, 100)}});
    };
    if (whisper_full_with_state(context, state.get(), params, audio.data(), int(audio.size())) != 0)
        return fail("decode");
    for (int i = 0; i < whisper_full_n_segments_from_state(state.get()); ++i) {
        Segment line{int(whisper_full_get_segment_t0_from_state(state.get(), i) * 10),
                     int(whisper_full_get_segment_t1_from_state(state.get(), i) * 10),
                     QString::fromUtf8(whisper_full_get_segment_text_from_state(state.get(), i)), {}};
        for (int j = 0; j < whisper_full_n_tokens_from_state(state.get(), i); ++j) {
            const auto token = whisper_full_get_token_data_from_state(state.get(), i, j);
            if (token.id >= whisper_token_eot(context)) continue;
            const auto *bytes = whisper_full_get_token_text_from_state(context, state.get(), i, j);
            line.tokens.append({bytes, int(token.t_dtw * 10), token.p});
        }
        lines.append(std::move(line));
    }
    return 0;
}

// The transcript is complete without this step, so a failure keeps it as it was.
Segments separate(whisper_context *context, const std::vector<float> &audio, const QByteArray &language,
                  const QJsonObject &tuning, const Segments &lines) {
    try {
        auto annotated = lines;
        WhisperListener listener(context, audio, language, tuning["speakerMargin"].toDouble(4));
        annotate(annotated, language, listener, [](int percent) {
            send({{"event", "speakers"}, {"percent", percent}});
        });
        return annotated;
    } catch (const std::exception &) {
        return lines;
    }
}

int transcribe(whisper_context *context, QByteArray language, const QJsonObject &job) {
    std::vector<float> audio;
    if (!loadSamples(audio)) return fail("audio");
    if (std::none_of(audio.begin(), audio.end(), [](float x) { return std::abs(x) > .0001f; }))
        return fail("silence");
    if (language == "auto") {
        const auto decision = detect(context, audio);
        if (!decision.certain) {
            send({{"event", "error"}, {"reason", "language"}, {"likely", decision.likely}});
            return 1;
        }
        language = decision.likely.toLatin1();
    }
    // Older vocabularies end one token earlier. For them the Cantonese
    // token reported by language detection would be the translate command.
    const int id = whisper_lang_id(language.constData());
    if (id < 0 || whisper_token_lang(context, id) >= whisper_token_translate(context)) {
        send({{"event", "error"}, {"reason", "unsupported-language"}, {"likely", QString::fromLatin1(language)}});
        return 1;
    }
    const auto widths = beams(language, job["enhanced"].toBool());
    Detector detector(nullptr, whisper_vad_free);
    if (widths.size() == 2) {
        detector = openDetector(job);
        if (!detector) return fail("detector");
    }
    // Only the retained segment text and token times survive each pass.
    Enhanced result;
    if (decode(context, audio, language, 1, widths.first(), result.lines)) return 1;
    if (widths.size() == 2) {
        Segments alternate;
        if (decode(context, audio, language, 2, widths.last(), alternate)) return 1;
        result = enhance(result.lines, alternate, [&](int a, int b) {
            return speechIn(detector.get(), audio, a, b);
        });
    }
    const int duration = int(audio.size() / 16);
    const auto srt = render(layout(separate(context, audio, language, job["tuning"].toObject(), result.lines), duration));
    if (srt.isEmpty()) return fail("silence");
    if (!valid(srt, duration)) return fail("invalid");
    QSaveFile output("result.srt");
    if (!output.open(QFile::WriteOnly) || output.write(srt) != srt.size() || !output.commit()) return fail("write");
    send({{"event", "done"}, {"language", QString::fromLatin1(language)}, {"warning", result.warning},
          {"added", result.added}, {"removed", result.removed}, {"segments", result.lines.size()}});
    return 0;
}

int run(const QJsonObject &job) {
    const auto action = job["action"].toString();
    const bool probe = action == "probe";
    if (!probe && action != "transcribe") return fail("request");
    ModelFile file(job["model"].toString());
    if (!file.open(QFile::ReadOnly)) return fail("model");
    const auto expected = job["digest"].toString().toLatin1();
    QByteArray digest;
    if (probe || !expected.isEmpty()) {
        QCryptographicHash hash(QCryptographicHash::Sha256);
        if (!hash.addData(&file) || !file.seek(0)) return fail("model");
        digest = hash.result().toHex();
        if (!expected.isEmpty() && digest != expected) return fail("changed");
    }
    // The detector is a single exact artifact. Check it before opening it as GGML.
    if (probe && job["detector"].toBool()) {
        if (expected.isEmpty()) return fail("model");
        send({{"event", "ready"}, {"family", "silero"}, {"backend", "cpu"}});
        send({{"event", "done"}, {"digest", QString::fromLatin1(digest)}});
        return 0;
    }
    const auto *model = identify(file);
    if (!model) return fail("model");
    const auto language = job["language"].toString().toLatin1();
    if (!probe && language != "auto" && !TranscriptionLanguage::codes().contains(QString::fromLatin1(language)))
        return fail("language");
    auto params = whisper_context_default_params();
    params.flash_attn = false;
    params.dtw_token_timestamps = !probe;
    params.dtw_aheads_preset = model->alignment;
    params.use_gpu = false;
#ifdef Q_OS_MACOS
    params.use_gpu = !probe && !job["cpu"].toBool() &&
        (ggml_backend_dev_by_type(GGML_BACKEND_DEVICE_TYPE_GPU) || ggml_backend_dev_by_type(GGML_BACKEND_DEVICE_TYPE_IGPU));
#endif
    auto loader = file.loader();
    Context ctx(whisper_init_with_params_no_state(&loader, params), whisper_free);
    if (!ctx && !file.incomplete && params.use_gpu && file.seek(0)) {
        params.use_gpu = false;
        ctx.reset(whisper_init_with_params_no_state(&loader, params));
    }
    if (!ctx || file.incomplete || !whisper_is_multilingual(ctx.get())) return fail("model");
    send({{"event", "ready"}, {"family", model->family}, {"backend", params.use_gpu ? "metal" : "cpu"}});
    if (!probe) return transcribe(ctx.get(), language, job);
    send({{"event", "done"}, {"digest", QString::fromLatin1(digest)}});
    return 0;
}
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const bool version = app.arguments().value(1) == "--version";
    if (!CpuBackend::load("whisper")) {
        std::fprintf(stderr, "No CPU backend in %s\n", qPrintable(QDir::toNativeSeparators(CpuBackend::searched())));
        return version ? 1 : fail("backend");
    }
    if (version) {
        std::printf("Player Whisper %s (CPU: %s)\n", whisper_version(), CpuBackend::features().c_str());
        return 0;
    }
    whisper_log_set([](ggml_log_level, const char *, void *) {}, nullptr);
    QFile input;
    if (!input.open(stdin, QFile::ReadOnly)) return fail("request");
    const auto request = input.read(65537);
    if (request.size() > 65536) return fail("request");
    try {
        return run(QJsonDocument::fromJson(request).object());
    } catch (const std::bad_alloc &) {
        return fail("memory");
    } catch (const std::exception &) {
        return fail("decode");
    }
}
