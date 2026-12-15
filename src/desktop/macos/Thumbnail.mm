#import "Thumbnail.h"
#include <algorithm>
#include <cmath>
extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavutil/time.h>
#include <libswscale/swscale.h>
}

namespace {
struct Thumbnail {
    AVFormatContext *input = avformat_alloc_context();
    AVCodecContext *decoder = nullptr;
    AVPacket *packet = av_packet_alloc();
    AVFrame *frame = av_frame_alloc();
    int64_t deadline = av_gettime_relative() + 3 * AV_TIME_BASE;

    ~Thumbnail() {
        av_frame_free(&frame);
        av_packet_free(&packet);
        avcodec_free_context(&decoder);
        avformat_close_input(&input);
    }

    static int expired(void *context) {
        return av_gettime_relative() > static_cast<Thumbnail *>(context)->deadline;
    }

    CGImageRef decode(NSURL *url, int side) {
        if (!input || !packet || !frame || !url.isFileURL) return nullptr;
        input->interrupt_callback = {expired, this};
        input->protocol_whitelist = av_strdup("file");
        input->format_whitelist = av_strdup("matroska,webm,avi,asf,flv,ogg,flac");
        input->probesize = 4 * 1024 * 1024;
        input->max_analyze_duration = 2 * AV_TIME_BASE;
        if (avformat_open_input(&input, url.fileSystemRepresentation, nullptr, nullptr) < 0 ||
            avformat_find_stream_info(input, nullptr) < 0) return nullptr;

        // In an audio file the video stream is the embedded cover, if present.
        const AVCodec *codec = nullptr;
        int index = av_find_best_stream(input, AVMEDIA_TYPE_VIDEO, -1, -1, &codec, 0);
        if (index < 0) return nullptr;
        AVStream *stream = input->streams[index];
        decoder = avcodec_alloc_context3(codec);
        if (!decoder || avcodec_parameters_to_context(decoder, stream->codecpar) < 0) return nullptr;
        decoder->thread_count = 1;
        decoder->max_pixels = 8192 * 4320;
        if (avcodec_open2(decoder, codec, nullptr) < 0) return nullptr;

        if (stream->disposition & AV_DISPOSITION_ATTACHED_PIC) {
            if (avcodec_send_packet(decoder, &stream->attached_pic) < 0 ||
                avcodec_receive_frame(decoder, frame) < 0) return nullptr;
        } else {
            // Skip opening titles where the container has a seek index.
            if (input->duration > AV_TIME_BASE) {
                int64_t start = input->start_time == AV_NOPTS_VALUE ? 0 : input->start_time;
                int64_t target = av_sat_add64(start, input->duration / 5);
                if (av_seek_frame(input, -1, target, AVSEEK_FLAG_BACKWARD) < 0)
                    av_seek_frame(input, -1, start, AVSEEK_FLAG_BACKWARD);
            }
            while (!expired(this)) {
                int result = av_read_frame(input, packet);
                if (result < 0) {
                    avcodec_send_packet(decoder, nullptr);
                    if (avcodec_receive_frame(decoder, frame) < 0) return nullptr;
                    break;
                }
                bool video = packet->stream_index == index;
                if (video) result = avcodec_send_packet(decoder, packet);
                av_packet_unref(packet);
                if (!video || result < 0) continue;
                if (avcodec_receive_frame(decoder, frame) == 0) break;
            }
        }
        if (expired(this) || frame->width <= 0 || frame->height <= 0) return nullptr;
        return scaleImage(side, av_guess_sample_aspect_ratio(input, stream, frame));
    }

    CGImageRef scaleImage(int side, AVRational sar) {
        double width = frame->width * (sar.num > 0 && sar.den > 0 ? av_q2d(sar) : 1.);
        double scale = side / std::max(width, double(frame->height));
        int w = std::max(1, int(std::round(width * scale)));
        int h = std::max(1, int(std::round(frame->height * scale)));
        SwsContext *scaler = sws_getContext(frame->width, frame->height, AVPixelFormat(frame->format),
            w, h, AV_PIX_FMT_RGBA, SWS_BILINEAR, nullptr, nullptr, nullptr);
        if (!scaler) return nullptr;
        CGColorSpaceRef rgb = CGColorSpaceCreateDeviceRGB();
        CGContextRef bitmap = CGBitmapContextCreate(nullptr, w, h, 8, 0, rgb, kCGImageAlphaNoneSkipLast);
        CGColorSpaceRelease(rgb);
        CGImageRef image = nullptr;
        if (bitmap) {
            uint8_t *pixels[] = {static_cast<uint8_t *>(CGBitmapContextGetData(bitmap)), nullptr, nullptr, nullptr};
            int strides[] = {int(CGBitmapContextGetBytesPerRow(bitmap)), 0, 0, 0};
            if (sws_scale(scaler, frame->data, frame->linesize, 0, frame->height, pixels, strides) == h)
                image = CGBitmapContextCreateImage(bitmap);
            CGContextRelease(bitmap);
        }
        sws_freeContext(scaler);
        return image;
    }
};
}

CGImageRef copyThumbnail(NSURL *file, int side) {
    if (side < 1 || side > 1024) return nullptr;
    return Thumbnail().decode(file, side);
}

void drawThumbnail(CGContextRef context, CGImageRef image) {
    // Quick Look requests points but can supply a pixel-sized drawing context.
    // Use its actual user-space bounds so a pre-scaled context works too.
    CGRect bounds = CGContextGetClipBoundingBox(context);
    CGFloat width = CGImageGetWidth(image), height = CGImageGetHeight(image);
    CGFloat fit = MIN(bounds.size.width / width, bounds.size.height / height);
    CGRect rect = CGRectMake(CGRectGetMidX(bounds) - width * fit / 2,
                             CGRectGetMidY(bounds) - height * fit / 2,
                             width * fit, height * fit);
    CGContextDrawImage(context, rect, image);
}
