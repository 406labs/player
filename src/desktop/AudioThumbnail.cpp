#include "AudioThumbnail.h"
#include "ThumbnailFrame.h"
#include <QPainter>
#include <algorithm>
#include <array>
#include <cmath>
extern "C" {
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}

namespace {
// One peak per 10 ms, up to the first 12 seconds. Keep short effects distinct
// even when the decoder emits a single large frame.
struct Waveform {
    std::array<float, 1200> peaks{};
    int count = 0;
    int position = 0;

    void add(const float *samples, int frames, int channels, int rate) {
        for (int i = 0; i < frames && count < int(peaks.size()); ++i) {
            for (int c = 0; c < channels; ++c)
                peaks[count] = std::max(peaks[count], std::min(1.f, std::abs(*samples++)));
            if (++position >= rate / 100) {
                ++count;
                position = 0;
            }
        }
    }

    QImage draw(int side) const {
        int length = count + (position != 0);
        if (!length) return {};
        QImage image(side, side, QImage::Format_RGB32);
        image.fill(QColor("#0e1b2e"));
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        const float maximum = std::max(0.001f, *std::max_element(peaks.begin(), peaks.begin() + length));
        const int bars = std::clamp(side / 5, 7, 25);
        const double step = 0.82 * side / bars;
        for (int i = 0; i < bars; ++i) {
            int start = length * i / bars;
            int end = std::max(start + 1, length * (i + 1) / bars);
            float peak = *std::max_element(peaks.begin() + start, peaks.begin() + end);
            double x = 0.09 * side + (i + 0.5) * step;
            double h = side * (0.012 + 0.31 * std::sqrt(peak / maximum));
            auto color = QColor::fromRgbF(0.27 + 0.3 * x / side, 0.94 - 0.2 * x / side, 0.79 + 0.2 * x / side);
            painter.setPen(QPen(color, step * 0.64, Qt::SolidLine, Qt::RoundCap));
            painter.drawLine(QLineF(x, side / 2.0 - h, x, side / 2.0 + h));
        }
        return image;
    }
};

struct Reader {
    QIODevice &source;
    const int64_t deadline = av_gettime_relative() + 3 * AV_TIME_BASE;
    AVFormatContext *input = avformat_alloc_context();
    AVIOContext *io = nullptr;
    AVCodecContext *decoder = nullptr;
    AVFrame *frame = av_frame_alloc();
    AVPacket *packet = av_packet_alloc();
    SwrContext *convert = swr_alloc();
    AVFrame *pcm = av_frame_alloc();

    ~Reader() {
        swr_free(&convert);
        av_frame_free(&pcm);
        av_packet_free(&packet);
        av_frame_free(&frame);
        avcodec_free_context(&decoder);
        avformat_close_input(&input);
        if (io) av_freep(&io->buffer);
        avio_context_free(&io);
    }

    static int expired(void *opaque) {
        return av_gettime_relative() > static_cast<Reader *>(opaque)->deadline;
    }
    static int read(void *opaque, uint8_t *data, int size) {
        if (expired(opaque)) return AVERROR_EXIT;
        auto n = static_cast<Reader *>(opaque)->source.read(reinterpret_cast<char *>(data), size);
        return n > 0 ? int(n) : n == 0 ? AVERROR_EOF : AVERROR(EIO);
    }
    static int64_t seek(void *opaque, int64_t offset, int whence) {
        QIODevice &file = static_cast<Reader *>(opaque)->source;
        if (whence == AVSEEK_SIZE) return file.size();
        if (whence != SEEK_SET || !file.seek(offset)) return AVERROR(EIO);
        return offset;
    }

    bool openDecoder(AVStream *stream) {
        avcodec_free_context(&decoder);
        auto codec = avcodec_find_decoder(stream->codecpar->codec_id);
        if (!codec) return false;
        decoder = avcodec_alloc_context3(codec);
        if (!decoder || avcodec_parameters_to_context(decoder, stream->codecpar) < 0) return false;
        decoder->thread_count = 1;
        decoder->max_pixels = 8192 * 4320;
        return avcodec_open2(decoder, codec, nullptr) == 0;
    }

    QImage picture(AVStream *stream, int side) {
        if (!openDecoder(stream) || !readThumbnailFrame(input, stream, decoder, packet, frame, deadline)) return {};
        const auto sar = av_guess_sample_aspect_ratio(input, stream, frame);
        double width = frame->width * (sar.num > 0 && sar.den > 0 ? av_q2d(sar) : 1.);
        double scale = side / std::max(width, double(frame->height));
        const QSize size(std::max(1, qRound(width * scale)), std::max(1, qRound(frame->height * scale)));
        QImage image(size, QImage::Format_ARGB32);
        if (image.isNull()) return {};
        auto *scaler = sws_getContext(frame->width, frame->height, AVPixelFormat(frame->format),
            size.width(), size.height(), AV_PIX_FMT_BGRA, SWS_BILINEAR, nullptr, nullptr, nullptr);
        if (!scaler) return {};
        uint8_t *out[4] = {image.bits()};
        int strides[4] = {int(image.bytesPerLine())};
        int rows = sws_scale(scaler, frame->data, frame->linesize, 0, frame->height, out, strides);
        sws_freeContext(scaler);
        return rows == size.height() ? image : QImage{};
    }

    QImage waveform(int track, int side) {
        if (!convert || !pcm || !openDecoder(input->streams[track])) return {};
        Waveform wave;
        while (!expired(this) && wave.count < int(wave.peaks.size()) && av_read_frame(input, packet) >= 0) {
            bool sent = packet->stream_index == track && avcodec_send_packet(decoder, packet) == 0;
            av_packet_unref(packet);
            if (!sent) continue;
            while (!expired(this) && avcodec_receive_frame(decoder, frame) == 0) {
                const int channels = frame->ch_layout.nb_channels;
                if (channels < 1 || channels > 8 || frame->sample_rate <= 0 || frame->nb_samples > 262144) return {};
                // PCM WAV may specify only a channel count. Use the same layout
                // on both sides of the conversion so no channel is remixed.
                if (frame->ch_layout.order == AV_CHANNEL_ORDER_UNSPEC)
                    av_channel_layout_default(&frame->ch_layout, channels);
                av_frame_unref(pcm);
                pcm->format = AV_SAMPLE_FMT_FLT;
                pcm->sample_rate = frame->sample_rate;
                if (av_channel_layout_copy(&pcm->ch_layout, &frame->ch_layout) < 0) return {};
                // The converter refuses a frame in another format, such as where two MP3s were joined.
                // Start it again, and if it still fails, draw what was read so far.
                if (swr_convert_frame(convert, pcm, frame) < 0) {
                    swr_close(convert);
                    if (swr_convert_frame(convert, pcm, frame) < 0) return wave.draw(side);
                }
                wave.add(reinterpret_cast<const float *>(pcm->data[0]), pcm->nb_samples, channels, pcm->sample_rate);
            }
        }
        return wave.draw(side);
    }

    QImage decode(int side, bool allowVideo) {
        if (!source.isReadable() || source.isSequential() || side <= 0 || side > 1024) return {};
        if (!input || !packet || !frame || !source.seek(0)) return {};
        auto *buffer = static_cast<uint8_t *>(av_malloc(32768));
        if (!buffer) return {};
        io = avio_alloc_context(buffer, 32768, 0, this, read, nullptr, seek);
        if (!io) { av_free(buffer); return {}; }
        input->pb = io;
        input->interrupt_callback = {expired, this};
        input->probesize = 4 * 1024 * 1024;
        input->max_analyze_duration = AV_TIME_BASE;
        input->protocol_whitelist = av_strdup("");
        input->format_whitelist = av_strdup(allowVideo
            ? "mp3,flac,ogg,wav,aiff,aac,mov,mp4,m4a,3gp,3g2,mj2,matroska,webm,avi,asf,flv,mpeg,mpegts"
            : "mp3,flac,ogg,wav,aiff,aac,mov,mp4,m4a,3gp,3g2,mj2");
        if (avformat_open_input(&input, nullptr, nullptr, nullptr) < 0 ||
            avformat_find_stream_info(input, nullptr) < 0 || expired(this)) return {};
        AVStream *cover = nullptr;
        for (unsigned i = 0; i < input->nb_streams; ++i) {
            auto *stream = input->streams[i];
            if (stream->codecpar->codec_type != AVMEDIA_TYPE_VIDEO) continue;
            if (!(stream->disposition & AV_DISPOSITION_ATTACHED_PIC))
                return allowVideo ? picture(stream, side) : QImage{};
            if (!cover) cover = stream;
        }
        int track = av_find_best_stream(input, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
        if (track < 0) return {};
        if (cover) {
            const auto image = picture(cover, side);
            if (!image.isNull()) return image;
            // The cover is damaged or too large to decode.
        }
        return waveform(track, side);
    }
};
}

QImage audioThumbnail(QIODevice &source, int side) {
    return Reader{source}.decode(side, false);
}

QImage explorerThumbnail(QIODevice &source, int side) {
    return Reader{source}.decode(side, true);
}
