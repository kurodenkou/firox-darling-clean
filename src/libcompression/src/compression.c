#include <compression.h>

#ifdef DARLING_COMPRESSION_BROTLI
#include <brotli/decode.h>
#include <brotli/encode.h>
#include <stdlib.h>

struct brotli_stream {
    compression_stream_operation operation;
    union {
        BrotliEncoderState *encoder;
        BrotliDecoderState *decoder;
    };
};
#endif

size_t
compression_encode_scratch_buffer_size(compression_algorithm algorithm) {
    return 0;
}

size_t
compression_encode_buffer(uint8_t * __restrict dst_buffer, size_t dst_size,
                          const uint8_t * __restrict src_buffer, size_t src_size,
                          void * __restrict __nullable scratch_buffer,
                          compression_algorithm algorithm) {
#ifdef DARLING_COMPRESSION_BROTLI
    if (algorithm == COMPRESSION_BROTLI &&
        BrotliEncoderCompress(6, BROTLI_DEFAULT_WINDOW, BROTLI_MODE_GENERIC,
                              src_size, src_buffer, &dst_size, dst_buffer))
        return dst_size;
#endif
    return 0;
}

size_t
compression_decode_scratch_buffer_size(compression_algorithm algorithm) {
    return 0;
}

size_t
compression_decode_buffer(uint8_t * __restrict dst_buffer, size_t dst_size,
                          const uint8_t * __restrict src_buffer, size_t src_size,
                          void * __restrict __nullable scratch_buffer,
                          compression_algorithm algorithm) {
#ifdef DARLING_COMPRESSION_BROTLI
    if (algorithm == COMPRESSION_BROTLI &&
        BrotliDecoderDecompress(src_size, src_buffer, &dst_size, dst_buffer) == BROTLI_DECODER_RESULT_SUCCESS)
        return dst_size;
#endif
    return 0;
}

compression_status
compression_stream_init(compression_stream * stream,
                        compression_stream_operation operation,
                        compression_algorithm algorithm) {
#ifdef DARLING_COMPRESSION_BROTLI
    if (algorithm == COMPRESSION_BROTLI &&
        (operation == COMPRESSION_STREAM_ENCODE || operation == COMPRESSION_STREAM_DECODE)) {
        struct brotli_stream *state = malloc(sizeof(*state));
        if (!state)
            return COMPRESSION_STATUS_ERROR;

        state->operation = operation;
        if (operation == COMPRESSION_STREAM_ENCODE) {
            state->encoder = BrotliEncoderCreateInstance(NULL, NULL, NULL);
            if (state->encoder)
                BrotliEncoderSetParameter(state->encoder, BROTLI_PARAM_QUALITY, 6);
        } else {
            state->decoder = BrotliDecoderCreateInstance(NULL, NULL, NULL);
        }

        if (operation == COMPRESSION_STREAM_ENCODE ? !state->encoder : !state->decoder) {
            free(state);
            return COMPRESSION_STATUS_ERROR;
        }
        stream->state = state;
        return COMPRESSION_STATUS_OK;
    }
#endif
    return COMPRESSION_STATUS_ERROR;
}

compression_status
compression_stream_process(compression_stream * stream,
                           int flags) {
#ifdef DARLING_COMPRESSION_BROTLI
    struct brotli_stream *state = stream->state;
    if (!state)
        return COMPRESSION_STATUS_ERROR;

    if (state->operation == COMPRESSION_STREAM_ENCODE) {
        BrotliEncoderOperation operation =
            flags & COMPRESSION_STREAM_FINALIZE ? BROTLI_OPERATION_FINISH : BROTLI_OPERATION_PROCESS;
        if (!BrotliEncoderCompressStream(state->encoder, operation,
                                         &stream->src_size, &stream->src_ptr,
                                         &stream->dst_size, &stream->dst_ptr, NULL))
            return COMPRESSION_STATUS_ERROR;
        return BrotliEncoderIsFinished(state->encoder) ? COMPRESSION_STATUS_END : COMPRESSION_STATUS_OK;
    }

    BrotliDecoderResult result = BrotliDecoderDecompressStream(state->decoder,
        &stream->src_size, &stream->src_ptr, &stream->dst_size, &stream->dst_ptr, NULL);
    if (result == BROTLI_DECODER_RESULT_SUCCESS)
        return COMPRESSION_STATUS_END;
    if (result == BROTLI_DECODER_RESULT_ERROR ||
        (result == BROTLI_DECODER_RESULT_NEEDS_MORE_INPUT && (flags & COMPRESSION_STREAM_FINALIZE)))
        return COMPRESSION_STATUS_ERROR;
    return COMPRESSION_STATUS_OK;
#else
    return COMPRESSION_STATUS_ERROR;
#endif
}

compression_status
compression_stream_destroy(compression_stream * stream) {
#ifdef DARLING_COMPRESSION_BROTLI
    struct brotli_stream *state = stream->state;
    if (state) {
        if (state->operation == COMPRESSION_STREAM_ENCODE)
            BrotliEncoderDestroyInstance(state->encoder);
        else
            BrotliDecoderDestroyInstance(state->decoder);
        free(state);
        stream->state = NULL;
        return COMPRESSION_STATUS_OK;
    }
#endif
    return COMPRESSION_STATUS_ERROR;
}

