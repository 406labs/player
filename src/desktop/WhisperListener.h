#pragma once
#include "TranscriptionDialogue.h"
#include <whisper.h>
#include <algorithm>
#include <memory>
#include <vector>

// Feeds Whisper's decoder a text it didn't choose and reads what it expects next.
class WhisperListener final : public TranscriptionCues::Listener {
public:
    WhisperListener(whisper_context *context, const std::vector<float> &audio, const QByteArray &language)
        : context(context), audio(audio), language(whisper_lang_id(language.constData())),
          state(whisper_init_state(context), whisper_free_state) {}

    bool open(int start, int end) override {
        const auto from = std::min(size_t(std::max(0, start)) * 16, audio.size());
        const auto to = std::min(size_t(std::max(0, end)) * 16, audio.size());
        past = 0;
        return state && to > from &&
            !whisper_pcm_to_mel_with_state(context, state.get(), audio.data() + from, int(to - from), threads) &&
            !whisper_encode_with_state(context, state.get(), 0, threads) &&
            feed({whisper_token_sot(context), whisper_token_lang(context, language),
                  whisper_token_transcribe(context), whisper_token_not(context)});
    }

    bool say(const QString &text) override { return feed(tokens(text)); }

    // Only compared with each other at one position, so the logits will do.
    double chance(const QString &text) override {
        const auto next = text.isEmpty() ? Tokens{whisper_token_eot(context)} : tokens(text);
        return next.empty() ? -1e9 : logits[next.front()];
    }

    // Base and Small expect a dash after almost any sentence.
    double margin() const override { return whisper_model_n_audio_state(context) < 1280 ? 4 : 1; }

private:
    using Tokens = std::vector<whisper_token>;
    static constexpr int threads = 4;

    Tokens tokens(const QString &text) const {
        const auto bytes = text.toUtf8();
        Tokens result(size_t(bytes.size()) + 1);
        const int count = whisper_tokenize(context, bytes.constData(), result.data(), int(result.size()));
        result.resize(size_t(std::max(0, count)));
        return result;
    }

    bool feed(const Tokens &next) {
        const int count = int(next.size());
        if (!count || past + count > whisper_n_text_ctx(context) ||
            whisper_decode_with_state(context, state.get(), next.data(), count, past, threads)) return false;
        past += count;
        // Only the last token's row is filled in.
        logits = whisper_get_logits_from_state(state.get()) + size_t(count - 1) * size_t(whisper_n_vocab(context));
        return true;
    }

    whisper_context *context;
    const std::vector<float> &audio;
    int language;
    std::unique_ptr<whisper_state, decltype(&whisper_free_state)> state;
    int past = 0;
    const float *logits = nullptr;
};
