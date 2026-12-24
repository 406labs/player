#include "WhisperProtocol.h"
#include "TranscriptionLanguage.h"
#include <whisper.h>

#include <ggml-backend.h>
#include <QCryptographicHash>
#include <QFile>
#include <QSaveFile>
#include <QtEndian>
#include <algorithm>
#include <cstdio>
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

// QFile supports Unicode paths even in MinGW builds. A short read at the
// tensor boundary is how the upstream loader detects the end of the file.
whisper_model_loader loaderFor(QFile &file) {
    return {&file, [](void *data, void *buffer, size_t bytes) -> size_t {
        auto &input = *static_cast<QFile *>(data);
        return size_t(std::max<qint64>(0, input.read(static_cast<char *>(buffer), qint64(bytes))));
    }, [](void *data) { return static_cast<QFile *>(data)->atEnd(); }, [](void *) {}};
}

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

QString timestamp(qint64 ms) {
    return QString::asprintf("%02lld:%02lld:%02lld,%03lld", ms / 3600000, ms / 60000 % 60, ms / 1000 % 60, ms % 1000);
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

int transcribe(whisper_context *context, QByteArray language) {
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
    params.beam_search.beam_size = language == "ja" ? 8 : 5;
    params.print_progress = params.print_realtime = params.print_timestamps = false;
    params.progress_callback = [](whisper_context *, whisper_state *, int percent, void *) {
        send({{"event", "progress"}, {"pass", 1}, {"percent", std::clamp(percent, 0, 100)}});
    };
    if (whisper_full_with_state(context, state.get(), params, audio.data(), int(audio.size())) != 0)
        return fail("decode");
    QSaveFile output("result.srt");
    if (!output.open(QFile::WriteOnly)) return fail("write");
    int count = 0;
    for (int i = 0; i < whisper_full_n_segments_from_state(state.get()); ++i) {
        const auto text = QString::fromUtf8(whisper_full_get_segment_text_from_state(state.get(), i)).trimmed();
        const qint64 a = whisper_full_get_segment_t0_from_state(state.get(), i) * 10;
        const qint64 b = whisper_full_get_segment_t1_from_state(state.get(), i) * 10;
        if (text.isEmpty() || b <= a) continue;
        const auto row = (QString::number(++count) + '\n' + timestamp(a) + " --> " + timestamp(b) + '\n' + text + "\n\n").toUtf8();
        if (output.write(row) != row.size()) return fail("write");
    }
    if (!count) return fail("silence");
    if (!output.commit()) return fail("write");
    send({{"event", "done"}, {"language", QString::fromLatin1(language)}});
    return 0;
}

int run(const QJsonObject &job) {
    const auto action = job["action"].toString();
    const bool probe = action == "probe";
    if (!probe && action != "transcribe") return fail("request");
    QFile file(job["model"].toString());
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
    params.use_gpu = false;
#ifdef Q_OS_MACOS
    params.use_gpu = !probe && !job["cpu"].toBool() &&
        (ggml_backend_dev_by_type(GGML_BACKEND_DEVICE_TYPE_GPU) || ggml_backend_dev_by_type(GGML_BACKEND_DEVICE_TYPE_IGPU));
#endif
    auto loader = loaderFor(file);
    Context ctx(whisper_init_with_params_no_state(&loader, params), whisper_free);
    if (!ctx && params.use_gpu && file.seek(0)) {
        params.use_gpu = false;
        ctx.reset(whisper_init_with_params_no_state(&loader, params));
    }
    if (!ctx || !whisper_is_multilingual(ctx.get())) return fail("model");
    send({{"event", "ready"}, {"family", model->family}, {"backend", params.use_gpu ? "metal" : "cpu"}});
    if (!probe) return transcribe(ctx.get(), language);
    send({{"event", "done"}, {"digest", QString::fromLatin1(digest)}});
    return 0;
}
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    if (app.arguments().value(1) == "--version") {
        std::printf("Player Whisper %s\n", whisper_version());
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
