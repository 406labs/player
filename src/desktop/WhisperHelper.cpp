#include "WhisperProtocol.h"
#include "CpuBackend.h"
#include "SpokenLanguages.h"
#include "TranscriptionLanguage.h"
#include "WhisperListener.h"

#include <ggml-backend.h>
#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QSaveFile>
#include <QtEndian>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <random>
#include <utility>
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

// Nothing when the engine itself failed, which isn't the same as an unclear language.
std::optional<TranscriptionLanguage::Decision> detect(whisper_context *context, const std::vector<float> &audio,
                                                      const char *&failure) {
    using namespace TranscriptionLanguage;
    State state(whisper_init_state(context), whisper_free_state);
    failure = "backend";
    if (!state) return {};
    failure = "decode";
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

// How likely each language is for the sound a state has just encoded. That costs one short step.
SpokenLanguages::Chances languagesIn(whisper_context *context, whisper_state *state) {
    const auto start = whisper_token_sot(context);
    if (whisper_decode_with_state(context, state, &start, 1, 0, 4)) return {};
    const float *logits = whisper_get_logits_from_state(state);
    SpokenLanguages::Chances result(size_t(whisper_lang_max_id()) + 1);
    // Older vocabularies end before the last language.
    const auto known = [&](size_t i) { return whisper_token_lang(context, int(i)) < whisper_token_translate(context); };
    float top = -std::numeric_limits<float>::infinity(), sum = 0;
    for (size_t i = 0; i < result.size(); ++i) if (known(i)) top = std::max(top, logits[whisper_token_lang(context, int(i))]);
    for (size_t i = 0; i < result.size(); ++i) if (known(i)) sum += result[i] = std::exp(logits[whisper_token_lang(context, int(i))] - top);
    for (auto &chance : result) chance /= sum;
    return result;
}

struct Pass {
    std::function<void(int percent)> progress;
    // Collects how likely each language is in each of Whisper's windows, if it's wanted.
    SpokenLanguages::Pieces *windows = nullptr;
    int length = 0, start = 0, lines = 0;
    bool begun = false;

    // Whisper calls this before it goes on with the next window, while the last one is still encoded.
    void next(whisper_context *context, whisper_state *state, int percent) {
        progress(std::clamp(percent, 0, 100));
        if (!windows) return;
        if (std::exchange(begun, true)) {
            windows->append({start, std::min(start + 30000, length), languagesIn(context, state)});
            // The next one starts after the last line, or right after this window. Only the percentage tells which.
            const int count = whisper_full_n_segments_from_state(state);
            const auto here = (percent + .5) * length / 100;
            int next = start + 30000;
            if (count > lines) {
                const int end = int(whisper_full_get_segment_t1_from_state(state, count - 1) * 10);
                if (std::abs(end - here) < std::abs(next - here)) next = end;
            }
            start = next;
            lines = count;
        }
    }
};

int decode(whisper_context *context, const std::vector<float> &audio, const QByteArray &language,
           int beam, Segments &lines, Pass pass) {
    State state(whisper_init_state(context), whisper_free_state);
    if (!state) return fail("backend");
    pass.length = int(audio.size() / 16);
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
    params.progress_callback = [](whisper_context *context, whisper_state *state, int percent, void *data) {
        static_cast<Pass *>(data)->next(context, state, percent);
    };
    if (whisper_full_with_state(context, state.get(), params, audio.data(), int(audio.size())) != 0)
        return fail("decode");
    for (int i = 0; i < whisper_full_n_segments_from_state(state.get()); ++i) {
        Segment line{int(whisper_full_get_segment_t0_from_state(state.get(), i) * 10),
                     int(whisper_full_get_segment_t1_from_state(state.get(), i) * 10),
                     QString::fromUtf8(whisper_full_get_segment_text_from_state(state.get(), i)), {}};
        // A loop can end in the middle of a character.
        line.text.remove(QChar::ReplacementCharacter);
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

// Listens to short pieces. Whisper normally hears 30 seconds at a time, however short a piece is.
class Ear {
public:
    Ear(whisper_context *context, const std::vector<float> &audio, SpokenLanguages::Size size)
        : context(context), audio(audio), state(whisper_init_state(context), whisper_free_state) {
        if (!state) return;
        // whisper.cpp only takes the length of its window along with a transcription. This one ends before it starts.
        auto params = whisper_full_default_params(WHISPER_SAMPLING_GREEDY);
        params.audio_ctx = (size.longest + 1000) / 20;
        params.print_progress = false;
        params.encoder_begin_callback = [](whisper_context *, whisper_state *, void *) { return false; };
        std::vector<float> nothing(3 * WHISPER_SAMPLE_RATE);
        if (whisper_full_with_state(context, state.get(), params, nothing.data(), int(nothing.size()))) state.reset();
        silence = hear(nothing.data(), int(nothing.size()));
        // A model can have another favorite language for a rumble than for silence.
        std::minstd_rand random;
        float level = 0;
        for (auto &sample : nothing) sample = level = .98f * level + .1f * (float(random()) / float(random.max()) - .5f);
        const auto noise = hear(nothing.data(), int(nothing.size()));
        for (size_t i = 0; i < noise.size(); ++i) silence[i] = std::max(silence[i], noise[i]);
    }
    void hear(SpokenLanguages::Piece &piece) {
        const auto from = std::min(size_t(piece.start) * 16, audio.size()), to = std::min(size_t(piece.end) * 16, audio.size());
        piece.heard = hear(audio.data() + from, int(to - from));
    }
    // What this model says when nobody speaks.
    SpokenLanguages::Chances silence;
private:
    SpokenLanguages::Chances hear(const float *samples, int count) {
        SpokenLanguages::Chances result;
        if (state && count > 0 && !whisper_pcm_to_mel_with_state(context, state.get(), samples, count, 4) &&
            !whisper_encode_with_state(context, state.get(), 0, 4)) result = languagesIn(context, state.get());
        // Nobody knows, which isn't the same as not having listened.
        if (result.empty()) result.resize(size_t(whisper_lang_max_id()) + 1);
        return result;
    }
    whisper_context *context;
    const std::vector<float> &audio;
    State state;
};

// Which language is spoken when. Most videos only have one, and then this ends after a few windows.
SpokenLanguages::Parts listen(whisper_context *context, const std::vector<float> &audio, int main,
                              const SpokenLanguages::Pieces &windows) {
    using namespace SpokenLanguages;
    const auto doubts = doubtful(windows, main);
    if (doubts.isEmpty()) return {};
    int shown = -1;
    const auto report = [&](qint64 done, qint64 all) {
        if (const int percent = int(100 * done / std::max<qint64>(1, all)); percent > shown) send({{"event", "checking"}, {"percent", shown = percent}});
    };
    QList<int> languages;
    {
        Ear ear(context, audio, careful);
        auto pieces = cut(audio, careful);
        for (qsizetype i = 0; i < doubts.size() && languages.isEmpty(); ++i) {
            report(i, doubts.size() * 5);
            const auto &window = windows[doubts[i]];
            for (auto &piece : pieces) if (piece.end > window.start && piece.start < window.end && piece.heard.empty()) ear.hear(piece);
            languages = accepted(pieces, main, ear.silence);
        }
    }
    if (languages.isEmpty()) return {};
    Ear ear(context, audio, fine);
    auto pieces = cut(audio, fine);
    for (auto &piece : pieces) {
        report(piece.start, pieces.last().end);
        if (possible(piece, windows, main, languages)) ear.hear(piece);
    }
    // There can be more than one, and the main one is only what the video says or a few samples.
    for (const int language : accepted(pieces, main, ear.silence)) if (!languages.contains(language)) languages << language;
    return follow(pieces, QList<int>{main} + languages, ear.silence);
}

// The lines of a part. Without other languages, that's the whole video.
struct Run { int start, end; QByteArray language; Segments lines; };

// The transcript is complete without this step, so a failure keeps it as it was.
Segments separate(whisper_context *context, const std::vector<float> &audio, const QJsonObject &tuning, const QList<Run> &runs) {
    Segments lines;
    for (const auto &run : runs) lines += run.lines;
    try {
        Segments annotated;
        WhisperListener listener(context, audio, tuning["speakerMargin"].toDouble(4));
        for (const auto &run : runs) {
            auto part = run.lines;
            listener.setLanguage(run.language);
            annotate(part, run.language, listener, [&](int percent) {
                send({{"event", "speakers"}, {"percent", int((annotated.size() * 100 + part.size() * percent) / lines.size())}});
            });
            annotated += part;
        }
        return annotated;
    } catch (const std::exception &) {
        return lines;
    }
}

// Transcribes the parts in other languages and puts them in place of what was heard there before.
int transcribeParts(whisper_context *context, const std::vector<float> &audio, int main, const Segments &lines,
                    const SpokenLanguages::Parts &parts, QList<Run> &runs) {
    using namespace SpokenLanguages;
    QMap<int, Segments> found;
    QList<int> others;
    qint64 total = 0, done = 0;
    for (const auto &part : parts) {
        if (part.language == main) continue;
        if (!others.contains(part.language)) others << part.language;
        total += part.end - part.start;
    }
    for (const int language : std::as_const(others)) {
        const QByteArray code = whisper_lang_str(language);
        for (const auto &batch : batches(parts, language)) {
            qint64 length = 0;
            for (const auto &part : batch) length += part.end - part.start;
            Segments heard;
            if (decode(context, join(audio, batch), code, beams(code, false).first(), heard, {[&](int percent) {
                    send({{"event", "part"}, {"language", QString::fromLatin1(code)}, {"percent", int((done * 100 + length * percent) / total)}});
                }})) return 1;
            for (const auto &part : batch) found[part.start] = clip(restore(heard, batch), part.start, part.end);
            done += length;
        }
    }
    const QByteArray usual = whisper_lang_str(main);
    runs.clear();
    for (const auto &part : parts) {
        // What sounded like speech in another language can turn out to be none. Then it stays as it was.
        if (const auto &there = found[part.start]; !there.isEmpty()) runs << Run{part.start, part.end, whisper_lang_str(part.language), there};
        else if (!runs.isEmpty() && runs.last().language == usual) runs.last().end = part.end;
        else runs << Run{part.start, part.end, usual, {}};
    }
    for (auto &run : runs) if (run.language == usual) run.lines = clip(lines, run.start, run.end);
    runs.removeIf([](const Run &run) { return run.lines.isEmpty(); });
    return 0;
}

int transcribe(whisper_context *context, QByteArray language, const QJsonObject &job) {
    std::vector<float> audio;
    if (!loadSamples(audio)) return fail("audio");
    if (std::none_of(audio.begin(), audio.end(), [](float x) { return std::abs(x) > .0001f; }))
        return fail("silence");
    if (language == "auto") {
        const char *failure = nullptr;
        const auto heard = detect(context, audio, failure);
        if (!heard) return fail(failure);
        const auto &decision = *heard;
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
    const auto progress = [](int pass) {
        return [pass](int percent) { send({{"event", "progress"}, {"pass", pass}, {"percent", percent}}); };
    };
    // Only the retained segment text and token times survive each pass.
    Enhanced result;
    SpokenLanguages::Pieces windows;
    // A language that someone chose is for the whole video.
    const bool several = job["several"].toBool();
    if (decode(context, audio, language, widths.first(), result.lines, {progress(1), several ? &windows : nullptr})) return 1;
    if (widths.size() == 2) {
        Segments alternate;
        if (decode(context, audio, language, widths.last(), alternate, {progress(2)})) return 1;
        result = enhance(result.lines, alternate, [&](int a, int b) {
            return speechIn(detector.get(), audio, a, b);
        });
    }
    const int duration = int(audio.size() / 16);
    const QList<Run> whole{{0, duration, language, result.lines}};
    auto runs = whole;
    const auto write = [&] { return render(layout(separate(context, audio, job["tuning"].toObject(), runs), duration)); };
    const auto heard = listen(context, audio, id, windows);
    const bool mixed = std::any_of(heard.cbegin(), heard.cend(), [&](const auto &part) { return part.language != id; });
    if (mixed && transcribeParts(context, audio, id, result.lines, heard, runs)) return 1;
    auto srt = write();
    if (mixed && !valid(srt, duration)) {
        // The first pass is complete without the other languages.
        runs = whole;
        srt = write();
    }
    if (srt.isEmpty()) return fail("silence");
    if (!valid(srt, duration)) return fail("invalid");
    // The main language is the one with the most lines. One that's only in a few of them isn't worth a mention.
    QMap<QString, qsizetype> spoken;
    qsizetype all = 0;
    for (const auto &run : std::as_const(runs)) {
        spoken[QString::fromLatin1(run.language)] += run.lines.size();
        all += run.lines.size();
    }
    auto languages = spoken.keys();
    std::stable_sort(languages.begin(), languages.end(), [&](const auto &a, const auto &b) { return spoken[a] > spoken[b]; });
    const auto most = languages.takeFirst();
    languages.removeIf([&](const QString &code) { return spoken[code] * 20 < all; });
    QJsonArray parts;
    for (const auto &run : std::as_const(runs))
        if (const auto code = QString::fromLatin1(run.language); code != most) parts.append(QJsonArray{run.start, run.end, code});
    const auto save = [](const QString &name, const QByteArray &data) {
        QSaveFile output(name);
        return output.open(QFile::WriteOnly) && output.write(data) == data.size() && output.commit();
    };
    if ((!parts.isEmpty() && !save("languages.json", QJsonDocument(parts).toJson(QJsonDocument::Compact))) || !save("result.srt", srt))
        return fail("write");
    send({{"event", "done"}, {"language", most}, {"others", QJsonArray::fromStringList(languages)}, {"warning", result.warning},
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
    // Checking a model doesn't need the GPU, and finding one takes a moment.
    const auto gpu = probe || job["cpu"].toBool() ? nullptr : CpuBackend::gpu("whisper");
    params.use_gpu = gpu;
    params.gpu_device = gpu ? CpuBackend::gpuIndex(gpu) : 0;
    auto loader = file.loader();
    Context ctx(whisper_init_with_params_no_state(&loader, params), whisper_free);
    bool fallback = false;
    if (!ctx && !file.incomplete && params.use_gpu && file.seek(0)) {
        params.use_gpu = false;
        ctx.reset(whisper_init_with_params_no_state(&loader, params));
        fallback = true;
    }
    if (!ctx || file.incomplete || !whisper_is_multilingual(ctx.get())) return fail("model");
    QJsonObject ready{{"event", "ready"}, {"family", model->family}, {"backend", params.use_gpu ? WhisperProtocol::gpu : "cpu"}};
#ifdef PLAYER_GGML_VULKAN
    if (fallback) ready["fallback"] = true;
#else
    (void)fallback;
#endif
    send(ready);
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
        return version ? 1 : fail("missing");
    }
    if (version) {
        std::printf("Player Whisper %s (CPU: %s%s)\n", whisper_version(), CpuBackend::features().c_str(),
                    CpuBackend::gpuName("whisper").c_str());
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
