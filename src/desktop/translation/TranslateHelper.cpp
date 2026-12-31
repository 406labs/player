#include "TranslationEngine.h"
#include "../CpuBackend.h"
#include "../WorkThreads.h"
#include <llama.h>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QThread>
#ifdef PLAYER_TRANSLATE_OPENSSL
#include <openssl/evp.h>
#endif
#include <cstdio>
#include <memory>
#include <stdexcept>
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

// How many threads work on the main processor while the graphics processor does the rest.
int fewThreads() { return qBound(1, QThread::idealThreadCount(), 4); }

template<typename T, void (*Free)(T *)>
using Owner = std::unique_ptr<T, decltype(Free)>;

// Verify the same open file that llama.cpp will read. Reading the GGUF in
// large blocks avoids per-read overhead from wrapping a FILE in a QIODevice.
bool verified(FILE *file, const QByteArray &expected) {
#ifdef PLAYER_TRANSLATE_OPENSSL
    Owner<EVP_MD_CTX, EVP_MD_CTX_free> hash(EVP_MD_CTX_new(), EVP_MD_CTX_free);
    if (!hash || EVP_DigestInit_ex(hash.get(), EVP_sha256(), nullptr) != 1) return false;
#else
    QCryptographicHash hash(QCryptographicHash::Sha256);
#endif
    std::vector<char> block(1024 * 1024);
    while (const auto n = std::fread(block.data(), 1, block.size(), file)) {
#ifdef PLAYER_TRANSLATE_OPENSSL
        if (EVP_DigestUpdate(hash.get(), block.data(), n) != 1) return false;
#else
        hash.addData(QByteArrayView(block.data(), qsizetype(n)));
#endif
    }
    if (std::ferror(file)) return false;
#ifdef PLAYER_TRANSLATE_OPENSSL
    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned int length = 0;
    if (EVP_DigestFinal_ex(hash.get(), digest, &length) != 1) return false;
    return QByteArray(reinterpret_cast<const char *>(digest), length).toHex() == expected;
#else
    return hash.result().toHex() == expected;
#endif
}

struct Session {
    Owner<llama_model, llama_model_free> model{nullptr, llama_model_free};
    Owner<llama_context, llama_free> context{nullptr, llama_free};
    Owner<llama_batch_ext, llama_batch_ext_free> batch{nullptr, llama_batch_ext_free};

    bool load(FILE *file, bool metal) {
        std::rewind(file);
        batch.reset();
        context.reset();
        model.reset();
        auto params = llama_model_default_params();
        // Zero offloaded layers alone still initializes registered GPU backends.
        static ggml_backend_dev_t cpuOnly[] = {nullptr};
        if (!metal) params.devices = cpuOnly;
        params.n_gpu_layers = metal ? 99 : 0;
        model.reset(llama_model_load_from_file_ptr(file, params));
        if (!model) return false;
        auto cp = llama_context_default_params();
        cp.n_ctx = 2048;
        cp.n_batch = 1024;
        cp.n_threads = cp.n_threads_batch = fewThreads();
        if (!params.n_gpu_layers) {
            cp.n_threads = cp.n_threads_batch = WorkThreads::choose(WorkThreads::find(), fewThreads());
            // It splits a sum by the number of threads, and the rounding then changes some of the words.
            cp.flash_attn_type = LLAMA_FLASH_ATTN_TYPE_DISABLED;
        }
        context.reset(llama_init_from_model(model.get(), cp));
        if (!context) return false;
        batch.reset(llama_batch_ext_init(context.get()));
        return bool(batch);
    }

    void decode(const llama_token *tokens, int count, int offset) {
        llama_batch_ext_clear(batch.get());
        for (int i = 0; i < count; ++i) {
            const auto item = llama_batch_ext_add_token(batch.get(), 0, tokens[i]);
            const llama_pos position = offset + i;
            if (item < 0 || !llama_batch_ext_set_pos(batch.get(), item, &position))
                throw std::runtime_error("batch");
        }
        llama_batch_ext_set_output_logits(batch.get(), count - 1, true);
        if (llama_process(context.get(), LLAMA_PROCESS_TYPE_DECODE, batch.get()) != 0)
            throw std::runtime_error("decode");
    }

    QString generate(const QString &query, int limit, const QByteArray &open, const QByteArray &close) {
        const auto *vocab = llama_model_get_vocab(model.get());
        std::vector<llama_token> prompt(1024);
        int used = 0;
        const auto append = [&](const QByteArray &bytes, bool special) {
            const int n = llama_tokenize(vocab, bytes.constData(), int(bytes.size()), prompt.data() + used,
                                         int(prompt.size()) - used, false, special);
            if (n <= 0) return false;
            used += n;
            return true;
        };
        // Only the template may contain control tokens. The model never gets
        // file names, cue timings, a tool interface or access to a network API.
        if (query.size() > 16384 || !append(open, true) || !append(query.toUtf8(), false) ||
            !append(close, true)) return {};
        llama_memory_clear(llama_get_memory(context.get()), true);
        decode(prompt.data(), used, 0);
        Owner<llama_sampler, llama_sampler_free> sampler(llama_sampler_init_greedy(), llama_sampler_free);
        QByteArray output;
        for (int i = 0; i < limit; ++i) {
            const auto token = llama_sampler_sample(sampler.get(), context.get(), -1);
            if (llama_vocab_is_eog(vocab, token))
                return output.isValidUtf8() ? QString::fromUtf8(output) : QString();
            char piece[4096];
            const int n = llama_token_to_piece(vocab, token, piece, sizeof(piece), 0, false);
            if (n < 0 || output.size() + n > 65536) return {};
            output.append(piece, n);
            decode(&token, 1, used + i);
        }
        return {};
    }
};

int run(const QJsonObject &job) {
    const auto path = job["model"].toString();
    const bool probe = job["action"] == "probe";
    if (!probe && job["action"] != "translate") return fail("request");
    // Player names the exact file it expects, so this helper can run any
    // model its llama.cpp supports.
    const auto family = job["family"].toString();
    const auto digest = job["digest"].toString();
    if (family.isEmpty() || digest.size() != 64) return fail("request");
    const QFileInfo info(path);
    if (!info.isFile() || info.size() != job["bytes"].toInteger()) return fail("changed");
#ifdef Q_OS_WIN
    FILE *handle = _wfopen(path.toStdWString().c_str(), L"rb");
#else
    FILE *handle = std::fopen(QFile::encodeName(path).constData(), "rb");
#endif
    if (!handle) return fail("model");
    std::unique_ptr<FILE, decltype(&std::fclose)> file(handle, std::fclose);
    if (!verified(handle, digest.toLatin1())) return fail("changed");
    if (probe) {
        send({{"event", "ready"}, {"family", family}, {"backend", "cpu"}});
        send({{"event", "done"}, {"digest", digest}});
        return 0;
    }
    const auto from = job["from"].toString(), to = job["to"].toString();
    if (from.size() > 80 || to.isEmpty() || to.size() > 80 || from == to) return fail("request");
    const auto tuning = job["tuning"].toObject();
    const auto open = tuning["open"].toString().toUtf8(), close = tuning["close"].toString().toUtf8();
    const TranslationEngine::Prompts prompts{tuning["lines"].toString(), tuning["line"].toString(),
                                             tuning["retry"].toString()};
    if (open.isEmpty() || close.isEmpty() || prompts.lines.isEmpty() || prompts.line.isEmpty() || prompts.retry.isEmpty())
        return fail("request");
    QFile source(job["source"].toString());
    if (!source.open(QFile::ReadOnly) || source.size() > 10000000) return fail("source");
    const auto rows = QJsonDocument::fromJson(source.readAll()).array();
    if (rows.isEmpty() || rows.size() > 50000) return fail("source");
    QList<QStringList> cues;
    for (const auto &row : rows) {
        const auto parts = row.toArray();
        if (parts.isEmpty() || parts.size() > 12) return fail("source");
        QStringList cue;
        for (const auto &part : parts) {
            if (part.toString().isEmpty()) return fail("source");
            cue << part.toString();
        }
        cues << cue;
    }
    llama_backend_init();
    Session session;
    bool metal = false;
#ifdef Q_OS_MACOS
    metal = !job["cpu"].toBool() && llama_supports_gpu_offload();
#endif
    if (!session.load(handle, metal)) {
        if (!metal || !session.load(handle, false)) return fail("model");
        metal = false;
    }
    send({{"event", "ready"}, {"family", family}, {"backend", metal ? "metal" : "cpu"}});
    const auto result = TranslationEngine::translate(cues, from, to, prompts,
        [&](const QString &query, int limit) { return session.generate(query, limit, open, close); },
        [](int n) { send({{"event", "progress"}, {"pass", 1}, {"percent", n}}); });
    if (result.cues.size() != cues.size() || result.retained == cues.size()) return fail("decode");
    QJsonArray output;
    for (const auto &cue : result.cues) output.append(QJsonArray::fromStringList(cue));
    const auto bytes = QJsonDocument(output).toJson(QJsonDocument::Compact);
    QFile dest(job["destination"].toString());
    if (!dest.open(QFile::WriteOnly | QFile::NewOnly) || dest.write(bytes) != bytes.size() || !dest.flush())
        return fail("write");
    send({{"event", "done"}, {"warning", result.retained > 0}, {"digest", digest}});
    return 0;
}
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const bool version = app.arguments().value(1) == "--version";
    if (!CpuBackend::load("translate")) {
        std::fprintf(stderr, "No CPU backend in %s\n", qPrintable(QDir::toNativeSeparators(CpuBackend::searched())));
        return version ? 1 : fail("missing");
    }
    if (version) {
        std::printf("Player Translate llama.cpp 1.2.0 (CPU: %s)\n", CpuBackend::features().c_str());
        std::printf("%s\n", WorkThreads::describe(fewThreads()).c_str());
        return 0;
    }
    if (!qEnvironmentVariableIsSet("PLAYER_TRANSLATE_DEBUG"))
        llama_log_set([](ggml_log_level, const char *, void *) {}, nullptr);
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
