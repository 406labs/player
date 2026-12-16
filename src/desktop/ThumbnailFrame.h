#pragma once

extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavutil/time.h>
}

// The Finder and Explorer providers both decode one frame, using the deadline
// of the original thumbnail request (including probing and seeking).
inline bool readThumbnailFrame(AVFormatContext *input, AVStream *stream, AVCodecContext *decoder,
                               AVPacket *packet, AVFrame *frame, int64_t deadline) {
    if (stream->disposition & AV_DISPOSITION_ATTACHED_PIC) {
        if (avcodec_send_packet(decoder, &stream->attached_pic) < 0 ||
            avcodec_receive_frame(decoder, frame) < 0) return false;
    } else {
        // Skip opening titles where the container has a seek index.
        if (input->duration > AV_TIME_BASE) {
            int64_t start = input->start_time == AV_NOPTS_VALUE ? 0 : input->start_time;
            int64_t target = av_sat_add64(start, input->duration / 5);
            if (av_seek_frame(input, -1, target, AVSEEK_FLAG_BACKWARD) < 0)
                av_seek_frame(input, -1, start, AVSEEK_FLAG_BACKWARD);
        }
        while (av_gettime_relative() <= deadline) {
            int result = av_read_frame(input, packet);
            if (result < 0) {
                avcodec_send_packet(decoder, nullptr);
                if (avcodec_receive_frame(decoder, frame) < 0) return false;
                break;
            }
            bool video = packet->stream_index == stream->index;
            if (video) result = avcodec_send_packet(decoder, packet);
            av_packet_unref(packet);
            if (!video || result < 0) continue;
            if (avcodec_receive_frame(decoder, frame) == 0) break;
        }
    }
    return av_gettime_relative() <= deadline && frame->width > 0 && frame->height > 0;
}
