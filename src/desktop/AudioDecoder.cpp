#include "AudioDecoder.h"
#include <algorithm>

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

QList<AudioStream> audioStreams(const QString &path) {
    AVFormatContext *input = nullptr;
    if (avformat_open_input(&input, path.toUtf8().constData(), nullptr, nullptr) < 0) return {};
    const auto list = [&] {
        QList<AudioStream> found;
        for (unsigned i = 0; i < input->nb_streams; ++i) {
            const auto *parameters = input->streams[i]->codecpar;
            if (parameters->codec_type != AVMEDIA_TYPE_AUDIO) continue;
            found.append({int(i), QString::fromLatin1(avcodec_get_name(parameters->codec_id)), anyDecoderStarts(parameters)});
        }
        return found;
    };
    auto result = list();
    // Some formats only say what a decoder needs once their packets are read.
    if (!std::all_of(result.cbegin(), result.cend(), [](const AudioStream &stream) { return stream.starts; }) &&
        avformat_find_stream_info(input, nullptr) >= 0) result = list();
    avformat_close_input(&input);
    return result;
}
