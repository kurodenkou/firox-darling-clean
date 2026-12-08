#include "AVVideoDecoder.h"

#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/mem.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <stdlib.h>
#include <unistd.h>

// The FFmpeg wrappers return Linux errno values to Mach-O callers.
enum { FFmpegTryAgain = -11 };

struct AVVideoDecoder {
    int fd;
    AVIOContext *input;
    AVFormatContext *format;
    AVCodecContext *codec;
    AVPacket *packet;
    AVFrame *frame;
    AVStream *stream;
    int streamIndex;
    bool draining;
    double frameInterval;
    double nextTime;
};

static int readInput(void *opaque, uint8_t *buffer, int size)
{
    AVVideoDecoder *decoder = opaque;
    ssize_t count;
    do {
        count = read(decoder->fd, buffer, size);
    } while (count < 0 && errno == EINTR);
    return count < 0 ? AVERROR(EIO) : (count == 0 ? AVERROR_EOF : (int)count);
}

static int64_t seekInput(void *opaque, int64_t offset, int whence)
{
    AVVideoDecoder *decoder = opaque;
    whence &= ~AVSEEK_FORCE;
    if (whence == AVSEEK_SIZE) {
        off_t original = lseek(decoder->fd, 0, SEEK_CUR);
        if (original < 0)
            return AVERROR(EIO);
        off_t size = lseek(decoder->fd, 0, SEEK_END);
        if (size < 0 || lseek(decoder->fd, original, SEEK_SET) < 0)
            return AVERROR(EIO);
        return size;
    }

    off_t position = lseek(decoder->fd, offset, whence);
    return position < 0 ? AVERROR(EIO) : position;
}

AVVideoDecoder *AVVideoDecoderOpen(const char *path)
{
    if (!path)
        return NULL;
    AVVideoDecoder *decoder = calloc(1, sizeof(*decoder));
    if (!decoder)
        return NULL;

    decoder->fd = open(path, O_RDONLY | O_CLOEXEC);
    if (decoder->fd < 0)
        goto failed;

    int bufferSize = 32768;
    uint8_t *buffer = av_malloc(bufferSize);
    if (!buffer)
        goto failed;
    decoder->input = avio_alloc_context(buffer, bufferSize, 0, decoder, readInput, NULL, seekInput);
    if (!decoder->input) {
        av_free(buffer);
        goto failed;
    }
    decoder->format = avformat_alloc_context();
    if (!decoder->format)
        goto failed;
    decoder->format->pb = decoder->input;
    decoder->format->flags |= AVFMT_FLAG_CUSTOM_IO;
    if (avformat_open_input(&decoder->format, NULL, NULL, NULL) < 0 ||
        avformat_find_stream_info(decoder->format, NULL) < 0)
        goto failed;

    const AVCodec *codec = NULL;
    decoder->streamIndex = av_find_best_stream(decoder->format, AVMEDIA_TYPE_VIDEO, -1, -1, &codec, 0);
    if (decoder->streamIndex < 0)
        goto failed;
    decoder->stream = decoder->format->streams[decoder->streamIndex];
    decoder->codec = avcodec_alloc_context3(codec);
    if (!decoder->codec ||
        avcodec_parameters_to_context(decoder->codec, decoder->stream->codecpar) < 0 ||
        avcodec_open2(decoder->codec, codec, NULL) < 0)
        goto failed;
    decoder->packet = av_packet_alloc();
    decoder->frame = av_frame_alloc();
    if (!decoder->packet || !decoder->frame)
        goto failed;

    double frameRate = av_q2d(av_guess_frame_rate(decoder->format, decoder->stream, NULL));
    decoder->frameInterval = isfinite(frameRate) && frameRate > 0 ? 1 / frameRate : 1.0 / 30;
    return decoder;

failed:
    AVVideoDecoderClose(decoder);
    return NULL;
}

void AVVideoDecoderClose(AVVideoDecoder *decoder)
{
    if (!decoder)
        return;
    av_frame_free(&decoder->frame);
    av_packet_free(&decoder->packet);
    avcodec_free_context(&decoder->codec);
    avformat_close_input(&decoder->format);
    if (decoder->input) {
        av_freep(&decoder->input->buffer);
        avio_context_free(&decoder->input);
    }
    if (decoder->fd >= 0)
        close(decoder->fd);
    free(decoder);
}

double AVVideoDecoderDuration(AVVideoDecoder *decoder)
{
    int64_t duration = decoder->stream->duration;
    if (duration != AV_NOPTS_VALUE)
        return duration * av_q2d(decoder->stream->time_base);
    duration = decoder->format->duration;
    return duration == AV_NOPTS_VALUE ? NAN : duration / (double)AV_TIME_BASE;
}

static int64_t streamStart(AVVideoDecoder *decoder)
{
    return decoder->stream->start_time == AV_NOPTS_VALUE ? 0 : decoder->stream->start_time;
}

bool AVVideoDecoderSeek(AVVideoDecoder *decoder, double seconds)
{
    double timestamp = seconds / av_q2d(decoder->stream->time_base) + streamStart(decoder);
    if (!isfinite(timestamp) || timestamp < -0x1p63 || timestamp >= 0x1p63 ||
        av_seek_frame(decoder->format, decoder->streamIndex, (int64_t)timestamp, AVSEEK_FLAG_BACKWARD) < 0)
        return false;
    avcodec_flush_buffers(decoder->codec);
    decoder->draining = false;
    decoder->nextTime = seconds;
    return true;
}

static uint8_t colorByte(double value)
{
    return (uint8_t)fmax(0, fmin(255, value + 0.5));
}

static void releasePixels(void *opaque, const void *data, size_t size)
{
    free((void *)data);
}

static CGImageRef copyImage(AVFrame *frame)
{
    int width = frame->width, height = frame->height;
    if (width <= 0 || height <= 0 || (size_t)width * height > 16777216 ||
        (frame->format != AV_PIX_FMT_YUV420P && frame->format != AV_PIX_FMT_YUVJ420P))
        return NULL;
    size_t stride = (size_t)width * 4;
    uint8_t *bytes = malloc(stride * height);
    if (!bytes)
        return NULL;

    bool fullRange = frame->color_range == AVCOL_RANGE_JPEG || frame->format == AV_PIX_FMT_YUVJ420P;
    double red = frame->colorspace == AVCOL_SPC_BT709 ? 0.2126 : 0.299;
    double blue = frame->colorspace == AVCOL_SPC_BT709 ? 0.0722 : 0.114;
    double green = 1 - red - blue;

    for (int y = 0; y < height; y++) {
        const uint8_t *luma = frame->data[0] + (ptrdiff_t)y * frame->linesize[0];
        const uint8_t *cb = frame->data[1] + (ptrdiff_t)(y / 2) * frame->linesize[1];
        const uint8_t *cr = frame->data[2] + (ptrdiff_t)(y / 2) * frame->linesize[2];
        uint8_t *row = bytes + y * stride;
        for (int x = 0; x < width; x++) {
            double Y = fullRange ? luma[x] : (luma[x] - 16) * (255.0 / 219);
            double U = (cb[x / 2] - 128) * (fullRange ? 1 : 255.0 / 224);
            double V = (cr[x / 2] - 128) * (fullRange ? 1 : 255.0 / 224);
            row[x * 4] = colorByte(Y + 2 * (1 - red) * V);
            row[x * 4 + 1] = colorByte(Y - 2 * (blue * (1 - blue) * U + red * (1 - red) * V) / green);
            row[x * 4 + 2] = colorByte(Y + 2 * (1 - blue) * U);
            row[x * 4 + 3] = 255;
        }
    }

    CGDataProviderRef provider = CGDataProviderCreateWithData(NULL, bytes, stride * height, releasePixels);
    if (!provider) {
        free(bytes);
        return NULL;
    }
    CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
    CGImageRef image = space ? CGImageCreate(width, height, 8, 32, stride, space,
        kCGImageAlphaPremultipliedLast | kCGBitmapByteOrder32Big, provider, NULL, true,
        kCGRenderingIntentDefault) : NULL;
    CGColorSpaceRelease(space);
    CGDataProviderRelease(provider);
    return image;
}

CGImageRef AVVideoDecoderCopyNextFrame(AVVideoDecoder *decoder, double *seconds, bool *ended)
{
    *ended = false;
    while (true) {
        int result = avcodec_receive_frame(decoder->codec, decoder->frame);
        if (result >= 0) {
            int64_t timestamp = decoder->frame->best_effort_timestamp;
            *seconds = timestamp == AV_NOPTS_VALUE ? decoder->nextTime :
                (timestamp - (double)streamStart(decoder)) * av_q2d(decoder->stream->time_base);
            decoder->nextTime = *seconds + decoder->frameInterval;
            CGImageRef image = copyImage(decoder->frame);
            av_frame_unref(decoder->frame);
            return image;
        }
        if (result != FFmpegTryAgain || decoder->draining) {
            *ended = result == AVERROR_EOF;
            return NULL;
        }

        do {
            av_packet_unref(decoder->packet);
            result = av_read_frame(decoder->format, decoder->packet);
        } while (result >= 0 && decoder->packet->stream_index != decoder->streamIndex);
        if (result == AVERROR_EOF) {
            decoder->draining = true;
            result = avcodec_send_packet(decoder->codec, NULL);
        } else if (result >= 0) {
            result = avcodec_send_packet(decoder->codec, decoder->packet);
        }
        av_packet_unref(decoder->packet);
        if (result < 0) {
            *ended = result == AVERROR_EOF;
            return NULL;
        }
    }
}
