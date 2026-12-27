#include "AudioDecoder.h"

extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
}

// mpv tries every decoder FFmpeg has for a codec.
static bool anyDecoderStarts(const AVCodecParameters *parameters) {
    void *position = nullptr;
    while (const auto *codec = av_codec_iterate(&position)) {
        if (codec->id != parameters->codec_id || !av_codec_is_decoder(codec)) continue;
        auto *decoder = avcodec_alloc_context3(codec);
        const bool started = decoder && avcodec_parameters_to_context(decoder, parameters) >= 0 &&
            avcodec_open2(decoder, codec, nullptr) == 0;
        avcodec_free_context(&decoder);
        if (started) return true;
    }
    return false;
}

bool audioDecoderStarts(const QString &path, int stream, const QString &codec) {
    AVFormatContext *input = nullptr;
    if (avformat_open_input(&input, path.toUtf8().constData(), nullptr, nullptr) < 0) return true;
    // mpv reads some containers itself and can number their streams differently.
    const auto parameters = [&]() -> const AVCodecParameters * {
        if (stream < 0 || unsigned(stream) >= input->nb_streams) return nullptr;
        const auto *found = input->streams[stream]->codecpar;
        return found->codec_type == AVMEDIA_TYPE_AUDIO && codec == avcodec_get_name(found->codec_id) ? found : nullptr;
    };
    // Some formats only say what the decoder needs once their packets are read.
    const bool result = (parameters() && anyDecoderStarts(parameters())) ||
        avformat_find_stream_info(input, nullptr) < 0 || !parameters() || anyDecoderStarts(parameters());
    avformat_close_input(&input);
    return result;
}
