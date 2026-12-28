#include "rd_encode.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <time.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

/* Try to include x264 */
#if defined(HAVE_X264)
#include <x264.h>
#define USE_X264 1
#else
#define USE_X264 0
#endif

/* Try to include FFmpeg for decoding */
#if defined(HAVE_FFMPEG)
#include <libavcodec/avcodec.h>
#include <libavutil/opt.h>
#include <libavutil/imgutils.h>
#include <libswscale/swscale.h>
#define USE_FFMPEG 1
#else
#define USE_FFMPEG 0
#endif

/* Internal encoder structure */
struct rd_encoder {
    rd_encoder_config config;
#if USE_X264
    x264_t *x264_handle;
    x264_picture_t pic_in, pic_out;
    x264_nal_t *nal;
    int n_nal;
    int64_t frame_num;
#else
    void *dummy_handle;
#endif
    /* Raw passthrough state (codec == RD_CODEC_RAW) */
    uint8_t *raw_buffer;
    size_t raw_buffer_size;
    int frame_count;
    rd_encoder_stats stats;
    int force_keyframe;
    int initialized;
};

/* Internal decoder structure */
struct rd_decoder {
    rd_decoder_config config;
#if USE_FFMPEG
    AVCodecContext *codec_ctx;
    AVFrame *frame;
    AVPacket *pkt;
    struct SwsContext *sws_ctx;
    uint8_t *output_buffer;
    int output_buffer_size;
#else
    void *dummy_handle;
#endif
    /* Raw passthrough state (codec == RD_CODEC_RAW) */
    uint8_t *raw_buffer;
    size_t raw_buffer_size;
    int initialized;
    int first_frame;
};

static uint64_t get_timestamp_us(void) {
#ifdef _WIN32
    LARGE_INTEGER freq, counter;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&counter);
    return counter.QuadPart * 1000000ULL / freq.QuadPart;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000ULL + ts.tv_nsec / 1000;
#endif
}

/* Convert our preset to x264 preset */
#if USE_X264
static const char *preset_to_x264(rd_encoder_preset preset) {
    static const char *presets[] = {
        "ultrafast", "superfast", "veryfast", "faster", "fast",
        "medium", "slow", "slower", "veryslow"
    };
    if (preset >= 0 && preset < (int)(sizeof(presets)/sizeof(presets[0]))) {
        return presets[preset];
    }
    return "fast";
}

static const char *tune_to_x264(rd_encoder_tune tune) {
    static const char *tunes[] = {
        NULL, "film", "animation", "grain", "stillimage",
        "fastdecode", "zerolatency", "psnr", "ssim"
    };
    if (tune >= 0 && tune < (int)(sizeof(tunes)/sizeof(tunes[0]))) {
        return tunes[tune];
    }
    return NULL;
}

static int profile_to_x264(rd_encoder_profile profile) {
    switch (profile) {
        case RD_ENC_PROFILE_BASELINE: return X264_PROFILE_BASELINE;
        case RD_ENC_PROFILE_MAIN: return X264_PROFILE_MAIN;
        case RD_ENC_PROFILE_HIGH: return X264_PROFILE_HIGH;
        case RD_ENC_PROFILE_HIGH10: return X264_PROFILE_HIGH10;
        case RD_ENC_PROFILE_HIGH422: return X264_PROFILE_HIGH422;
        case RD_ENC_PROFILE_HIGH444: return X264_PROFILE_HIGH444;
        default: return X264_PROFILE_HIGH;
    }
}

static int format_to_x264_csp(rd_frame_format format) {
    switch (format) {
        case RD_FRAME_BGRA32: return X264_CSP_BGRA;
        case RD_FRAME_RGBA32: return X264_CSP_RGBA;
        case RD_FRAME_BGR24: return X264_CSP_BGR;
        case RD_FRAME_RGB24: return X264_CSP_RGB;
        case RD_FRAME_NV12: return X264_CSP_NV12;
        case RD_FRAME_I420: return X264_CSP_I420;
        default: return X264_CSP_BGRA;
    }
}
#endif

/* Default configuration */
void rd_encoder_config_default(rd_encoder_config *config) {
    if (!config) return;
    memset(config, 0, sizeof(*config));
    config->codec = RD_CODEC_H264;
    config->width = 1920;
    config->height = 1080;
    config->fps_num = 30;
    config->fps_den = 1;
    config->input_format = RD_FRAME_BGRA32;
    config->preset = RD_ENC_PRESET_VERYFAST;
    config->tune = RD_ENC_TUNE_ZEROLATENCY;
    config->profile = RD_ENC_PROFILE_HIGH;
    config->rc_mode = RD_RC_CRF;
    config->bitrate = 5000;
    config->max_bitrate = 10000;
    config->bufsize = 10000;
    config->crf = 23;
    config->qp = 26;
    config->keyint_min = 30;
    config->keyint_max = 300;
    config->bframes = 0;
    config->ref_frames = 1;
    config->threads = 0;
    config->zerolatency = 1;
    config->repeat_headers = 1;
    config->audit = 0;
}

/* Packet management */
rd_encoded_packet *rd_packet_alloc(size_t capacity) {
    rd_encoded_packet *pkt = calloc(1, sizeof(rd_encoded_packet));
    if (!pkt) return NULL;
    if (capacity > 0) {
        pkt->data = malloc(capacity);
        if (!pkt->data) {
            free(pkt);
            return NULL;
        }
        pkt->capacity = capacity;
    }
    return pkt;
}

void rd_packet_free(rd_encoded_packet *packet) {
    if (!packet) return;
    free(packet->data);
    free(packet);
}

int rd_packet_reserve(rd_encoded_packet *packet, size_t capacity) {
    if (!packet) return -1;
    if (packet->capacity >= capacity) return 0;
    uint8_t *new_data = realloc(packet->data, capacity);
    if (!new_data) return -1;
    packet->data = new_data;
    packet->capacity = capacity;
    return 0;
}

void rd_encoder_packet_free(rd_encoded_packet *packet) {
    rd_packet_free(packet);
}

/* Encoder implementation */
rd_encoder *rd_encoder_create(const rd_encoder_config *config) {
    if (!config) return NULL;

    rd_encoder *enc = calloc(1, sizeof(rd_encoder));
    if (!enc) return NULL;

    enc->config = *config;
    enc->force_keyframe = 0;
    enc->initialized = 0;
    memset(&enc->stats, 0, sizeof(enc->stats));

    if (config->codec == RD_CODEC_RAW) {
        /* Raw passthrough: allocate buffer for one frame */
        size_t frame_size = config->width * config->height * 4;  /* BGRA32 */
        enc->raw_buffer = malloc(frame_size);
        if (!enc->raw_buffer) {
            free(enc);
            return NULL;
        }
        enc->raw_buffer_size = frame_size;
        enc->initialized = 1;
        printf("[ENCODE] Raw BGRA32 passthrough encoder initialized: %dx%d\n", config->width, config->height);
        return enc;
    }

#if USE_X264
    x264_param_t param;
    x264_param_default_preset(&param, preset_to_x264(config->preset), tune_to_x264(config->tune));

    /* Basic settings */
    param.i_width = config->width;
    param.i_height = config->height;
    param.i_fps_num = config->fps_num;
    param.i_fps_den = config->fps_den;
    param.i_keyint_max = config->keyint_max;
    param.i_keyint_min = config->keyint_min;
    param.i_bframe = config->bframes;
    param.i_frame_reference = config->ref_frames;
    param.b_repeat_headers = config->repeat_headers;
    param.b_annexb = 1;  /* Annex B format (start codes) */

    /* Profile */
    x264_param_apply_profile(&param, preset_to_x264(profile_to_x264(config->profile)));

    /* Rate control */
    switch (config->rc_mode) {
        case RD_RC_CQP:
            param.rc.i_rc_method = X264_RC_CQP;
            param.rc.i_qp_constant = config->qp;
            break;
        case RD_RC_CRF:
            param.rc.i_rc_method = X264_RC_CRF;
            param.rc.f_rf_constant = config->crf;
            param.rc.f_rf_constant_max = config->crf + 5;
            break;
        case RD_RC_ABR:
            param.rc.i_rc_method = X264_RC_ABR;
            param.rc.i_bitrate = config->bitrate;
            param.rc.i_vbv_max_bitrate = config->max_bitrate > 0 ? config->max_bitrate : config->bitrate * 2;
            param.rc.i_vbv_buffer_size = config->bufsize;
            break;
        case RD_RC_VBR:
            param.rc.i_rc_method = X264_RC_ABR;
            param.rc.i_bitrate = config->bitrate;
            param.rc.i_vbv_max_bitrate = config->max_bitrate;
            param.rc.i_vbv_buffer_size = config->bufsize;
            break;
        case RD_RC_CBR:
            param.rc.i_rc_method = X264_RC_CBR;
            param.rc.i_bitrate = config->bitrate;
            param.rc.i_vbv_max_bitrate = config->bitrate;
            param.rc.i_vbv_buffer_size = config->bufsize;
            break;
    }

    /* Threading */
    if (config->threads > 0) {
        param.i_threads = config->threads;
    } else {
        param.i_threads = X264_SYS_THREADS_AUTO;
    }

    /* Zero latency */
    if (config->zerolatency) {
        param.i_sync_lookahead = 0;
        param.rc.i_lookahead = 0;
        param.b_sliced_threads = 1;
        param.i_bframe = 0;
    }

    /* Color space */
    param.i_csp = format_to_x264_csp(config->input_format);

    /* Fast first pass */
    param.analyse.b_fast_pskip = 1;
    param.analyse.b_dct_decimate = 1;

    /* Open encoder */
    enc->x264_handle = x264_encoder_open(&param);
    if (!enc->x264_handle) {
        fprintf(stderr, "[ENCODE] x264_encoder_open failed\n");
        free(enc);
        return NULL;
    }

    /* Allocate pictures */
    x264_picture_alloc(&enc->pic_in, param.i_csp, param.i_width, param.i_height);
    x264_picture_init(&enc->pic_out);

    enc->frame_num = 0;
    enc->initialized = 1;

    printf("[ENCODE] x264 initialized: %dx%d @ %d/%d fps, %s, %s\n",
           config->width, config->height, config->fps_num, config->fps_den,
           preset_to_x264(config->preset), tune_to_x264(config->tune));

#else
    fprintf(stderr, "[ENCODE] x264 not available, encoder disabled\n");
    free(enc);
    return NULL;
#endif

    return enc;
}

void rd_encoder_destroy(rd_encoder *enc) {
    if (!enc) return;

    if (enc->config.codec == RD_CODEC_RAW) {
        free(enc->raw_buffer);
        free(enc);
        return;
    }

#if USE_X264
    if (enc->x264_handle) {
        /* Flush encoder */
        x264_nal_t *nal;
        int n_nal;
        while (x264_encoder_encode(enc->x264_handle, &nal, &n_nal, NULL, NULL) > 0) {
            /* Discard flushed packets */
        }

        x264_encoder_close(enc->x264_handle);
        enc->x264_handle = NULL;
    }
    x264_picture_clean(&enc->pic_in);
#endif

    free(enc);
}

rd_encoded_packet *rd_encoder_encode(rd_encoder *enc, const void *frame_data, int width, int height, int stride) {
    if (!enc || !enc->initialized || !frame_data) return NULL;

    if (enc->config.codec == RD_CODEC_RAW) {
        /* Raw passthrough: copy frame data */
        size_t frame_size = (size_t)width * height * 4;  /* BGRA32 */
        if (enc->raw_buffer_size < frame_size) {
            enc->raw_buffer = realloc(enc->raw_buffer, frame_size);
            if (!enc->raw_buffer) return NULL;
            enc->raw_buffer_size = frame_size;
        }
        if (stride == width * 4) {
            memcpy(enc->raw_buffer, frame_data, frame_size);
        } else {
            for (int y = 0; y < height; y++) {
                memcpy(enc->raw_buffer + y * width * 4,
                       (const uint8_t *)frame_data + y * stride,
                       width * 4);
            }
        }

        rd_encoded_packet *pkt = rd_packet_alloc(frame_size);
        if (!pkt) return NULL;
        memcpy(pkt->data, enc->raw_buffer, frame_size);
        pkt->size = frame_size;
        pkt->frame_type = RD_FRAME_IDR;
        pkt->is_keyframe = 1;
        pkt->timestamp_us = get_timestamp_us();
        pkt->frame_number = enc->frame_count++;
        return pkt;
    }

#if USE_X264
    uint64_t start_time = 0;
    if (enc->config.audit) {
        LARGE_INTEGER freq, counter;
        QueryPerformanceFrequency(&freq);
        QueryPerformanceCounter(&counter);
        start_time = counter.QuadPart * 1000000ULL / freq.QuadPart;
    }

    /* Setup input picture */
    enc->pic_in.i_pts = enc->frame_num;
    enc->pic_in.i_type = enc->force_keyframe ? X264_TYPE_IDR : X264_TYPE_AUTO;
    enc->force_keyframe = 0;

    /* Copy frame data */
    int csp = format_to_x264_csp(enc->config.input_format);
    int w = width > 0 ? width : enc->config.width;
    int h = height > 0 ? height : enc->config.height;
    int s = stride > 0 ? stride : w * 4;

    if (csp == X264_CSP_BGRA || csp == X264_CSP_RGBA) {
        for (int y = 0; y < h; y++) {
            memcpy(enc->pic_in.img.plane[0] + y * enc->pic_in.img.i_stride[0],
                   (const uint8_t *)frame_data + y * s, w * 4);
        }
    } else if (csp == X264_CSP_I420 || csp == X264_CSP_NV12) {
        fprintf(stderr, "[ENCODE] YUV input not yet supported, need conversion\n");
        return NULL;
    }

    /* Encode */
    int frame_size = x264_encoder_encode(enc->x264_handle, &enc->nal, &enc->n_nal,
                                          &enc->pic_in, &enc->pic_out);

    if (frame_size < 0) {
        fprintf(stderr, "[ENCODE] x264_encoder_encode failed: %d\n", frame_size);
        return NULL;
    }

    uint64_t elapsed = 0;
    if (enc->config.audit) {
        LARGE_INTEGER freq, counter;
        QueryPerformanceFrequency(&freq);
        QueryPerformanceCounter(&counter);
        elapsed = counter.QuadPart * 1000000ULL / freq.QuadPart - start_time;
    }

    /* Update stats */
    enc->stats.frames_encoded++;
    enc->stats.total_bytes += frame_size;
    enc->stats.total_time_us += elapsed;
    enc->stats.avg_fps = enc->stats.frames_encoded * 1000000.0 / enc->stats.total_time_us;
    enc->stats.avg_bitrate_kbps = enc->stats.total_bytes * 8.0 * enc->stats.avg_fps / 1000.0;
    enc->stats.last_qp = enc->pic_out.i_qpplus1 - 1;

    /* Deliver packets - return first packet only for simplicity */
    if (frame_size > 0 && enc->n_nal > 0) {
        rd_encoded_packet *pkt = rd_packet_alloc(frame_size);
        if (!pkt) return NULL;
        size_t offset = 0;
        for (int i = 0; i < enc->n_nal; i++) {
            memcpy(pkt->data + offset, enc->nal[i].p_payload, enc->nal[i].i_payload);
            offset += enc->nal[i].i_payload;
        }
        pkt->size = offset;
        pkt->frame_type = (enc->nal[0].i_type == NAL_SLICE_IDR) ? RD_FRAME_IDR :
                         (enc->nal[0].i_type == NAL_SLICE) ? RD_FRAME_P : RD_FRAME_B;
        pkt->is_keyframe = (enc->nal[0].i_type == NAL_SLICE_IDR);
        pkt->timestamp_us = get_timestamp_us();
        pkt->frame_number = enc->frame_num;
        pkt->pts = enc->pic_out.i_pts;
        pkt->dts = enc->pic_out.i_dts;
        enc->stats.last_frame_type = pkt->frame_type;

        enc->frame_num++;
        return pkt;
    }

    enc->frame_num++;
    return NULL;
#else
    return NULL;
#endif
}

void rd_encoder_force_keyframe(rd_encoder *enc) {
    if (enc) enc->force_keyframe = 1;
}

int rd_encoder_set_bitrate(rd_encoder *enc, int bitrate_kbps) {
    if (!enc || !enc->initialized) return -1;

#if USE_X264
    x264_param_t param;
    x264_encoder_parameters(enc->x264_handle, &param);
    param.rc.i_bitrate = bitrate_kbps;
    param.rc.i_vbv_max_bitrate = bitrate_kbps * 2;
    return x264_encoder_reconfig(enc->x264_handle, &param) == 0 ? 0 : -1;
#else
    (void)bitrate_kbps;
    return -1;
#endif
}

void rd_encoder_get_stats(const rd_encoder *enc, rd_encoder_stats *stats) {
    if (enc && stats) *stats = enc->stats;
}

void rd_encoder_reset_stats(rd_encoder *enc) {
    if (enc) memset(&enc->stats, 0, sizeof(enc->stats));
}

/* Decoder implementation */
void rd_decoder_config_default(rd_decoder_config *config) {
    if (!config) return;
    memset(config, 0, sizeof(*config));
    config->codec = RD_CODEC_H264;
    config->width = 1920;
    config->height = 1080;
    config->output_format = RD_FRAME_BGRA32;
    config->threads = 0;
    config->low_latency = 1;
}

rd_decoder *rd_decoder_create(const rd_decoder_config *config) {
    if (!config) return NULL;

    rd_decoder *dec = calloc(1, sizeof(rd_decoder));
    if (!dec) return NULL;

    dec->config = *config;
    dec->initialized = 0;
    dec->first_frame = 1;

    if (config->codec == RD_CODEC_RAW) {
        /* Raw passthrough: allocate buffer for one frame */
        size_t frame_size = config->width * config->height * 4;  /* BGRA32 */
        dec->raw_buffer = malloc(frame_size);
        if (!dec->raw_buffer) {
            free(dec);
            return NULL;
        }
        dec->raw_buffer_size = frame_size;
        dec->initialized = 1;
        printf("[DECODE] Raw BGRA32 passthrough decoder initialized: %dx%d\n", config->width, config->height);
        return dec;
    }

#if USE_FFMPEG
    /* Find decoder */
    const AVCodec *codec = NULL;
    switch (config->codec) {
        case RD_CODEC_H264: codec = avcodec_find_decoder(AV_CODEC_ID_H264); break;
        case RD_CODEC_H265: codec = avcodec_find_decoder(AV_CODEC_ID_H265); break;
        case RD_CODEC_VP8: codec = avcodec_find_decoder(AV_CODEC_ID_VP8); break;
        case RD_CODEC_VP9: codec = avcodec_find_decoder(AV_CODEC_ID_VP9); break;
        case RD_CODEC_AV1: codec = avcodec_find_decoder(AV_CODEC_ID_AV1); break;
        default: codec = NULL; break;
    }

    if (!codec) {
        fprintf(stderr, "[DECODE] Codec not found\n");
        free(dec);
        return NULL;
    }

    dec->codec_ctx = avcodec_alloc_context3(codec);
    if (!dec->codec_ctx) {
        fprintf(stderr, "[DECODE] Failed to allocate codec context\n");
        free(dec);
        return NULL;
    }

    dec->codec_ctx->width = config->width;
    dec->codec_ctx->height = config->height;
    dec->codec_ctx->thread_count = config->threads > 0 ? config->threads : 0;
    dec->codec_ctx->flags |= AV_CODEC_FLAG_LOW_DELAY;

    if (config->low_latency) {
        dec->codec_ctx->flags2 |= AV_CODEC_FLAG2_FAST;
    }

    if (avcodec_open2(dec->codec_ctx, codec, NULL) < 0) {
        fprintf(stderr, "[DECODE] Failed to open codec\n");
        avcodec_free_context(&dec->codec_ctx);
        free(dec);
        return NULL;
    }

    dec->frame = av_frame_alloc();
    dec->pkt = av_packet_alloc();

    /* Setup sws context for format conversion */
    AVPixelFormat src_fmt = dec->codec_ctx->pix_fmt;
    AVPixelFormat dst_fmt;
    switch (config->output_format) {
        case RD_FRAME_BGRA32: dst_fmt = AV_PIX_FMT_BGRA; break;
        case RD_FRAME_RGBA32: dst_fmt = AV_PIX_FMT_RGBA; break;
        case RD_FRAME_BGR24: dst_fmt = AV_PIX_FMT_BGR24; break;
        case RD_FRAME_RGB24: dst_fmt = AV_PIX_FMT_RGB24; break;
        case RD_FRAME_NV12: dst_fmt = AV_PIX_FMT_NV12; break;
        case RD_FRAME_I420: dst_fmt = AV_PIX_FMT_YUV420P; break;
        default: dst_fmt = AV_PIX_FMT_BGRA; break;
    }

    dec->sws_ctx = sws_getContext(config->width, config->height, src_fmt,
                                   config->width, config->height, dst_fmt,
                                   SWS_BILINEAR, NULL, NULL, NULL);

    if (!dec->sws_ctx) {
        fprintf(stderr, "[DECODE] Failed to create sws context\n");
        rd_decoder_destroy(dec);
        return NULL;
    }

    dec->output_buffer_size = av_image_get_buffer_size(dst_fmt, config->width, config->height, 1);
    dec->output_buffer = av_malloc(dec->output_buffer_size);

    dec->initialized = 1;
    printf("[DECODE] FFmpeg decoder initialized: %dx%d\n", config->width, config->height);

#else
    fprintf(stderr, "[DECODE] FFmpeg not available, decoder disabled\n");
    free(dec);
    return NULL;
#endif

    return dec;
}

void rd_decoder_destroy(rd_decoder *dec) {
    if (!dec) return;

    if (dec->config.codec == RD_CODEC_RAW) {
        free(dec->raw_buffer);
        free(dec);
        return;
    }

#if USE_FFMPEG
    if (dec->sws_ctx) sws_freeContext(dec->sws_ctx);
    if (dec->output_buffer) av_free(dec->output_buffer);
    if (dec->frame) av_frame_free(&dec->frame);
    if (dec->pkt) av_packet_free(&dec->pkt);
    if (dec->codec_ctx) avcodec_free_context(&dec->codec_ctx);
#endif

    free(dec);
}

int rd_decoder_decode(rd_decoder *dec, const uint8_t *data, size_t size,
                     rd_frame_info *info_out, uint8_t **data_out, size_t *data_size_out) {
    if (!dec || !dec->initialized || !data || size == 0) return -1;

    if (dec->config.codec == RD_CODEC_RAW) {
        /* Raw passthrough: copy data directly */
        size_t frame_size = (size_t)dec->config.width * dec->config.height * 4;
        if (dec->raw_buffer_size < frame_size) {
            dec->raw_buffer = realloc(dec->raw_buffer, frame_size);
            if (!dec->raw_buffer) return -1;
            dec->raw_buffer_size = frame_size;
        }
        if (size < frame_size) return -1;  /* Incomplete frame */

        memcpy(dec->raw_buffer, data, frame_size);

        if (info_out) {
            info_out->width = dec->config.width;
            info_out->height = dec->config.height;
            info_out->format = dec->config.output_format;
            info_out->timestamp_us = get_timestamp_us();
            info_out->frame_number++;
            info_out->stride = dec->config.width * 4;
            info_out->data_size = frame_size;
        }
        if (data_out) *data_out = dec->raw_buffer;
        if (data_size_out) *data_size_out = frame_size;
        return 0;
    }

#if USE_FFMPEG
    dec->pkt->data = (uint8_t *)data;
    dec->pkt->size = (int)size;

    int ret = avcodec_send_packet(dec->codec_ctx, dec->pkt);
    if (ret < 0) {
        if (ret != AVERROR(EAGAIN) && ret != AVERROR_EOF) {
            fprintf(stderr, "[DECODE] avcodec_send_packet failed: %d\n", ret);
        }
        return ret == AVERROR(EAGAIN) ? 0 : -1;
    }

    while (ret >= 0) {
        ret = avcodec_receive_frame(dec->codec_ctx, dec->frame);
        if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) {
            return 0;
        } else if (ret < 0) {
            fprintf(stderr, "[DECODE] avcodec_receive_frame failed: %d\n", ret);
            return -1;
        }

        /* Convert to output format */
        uint8_t *dst_data[4] = {dec->output_buffer, NULL, NULL, NULL};
        int dst_linesize[4] = {0};

        if (dec->config.output_format == RD_FRAME_BGRA32 ||
            dec->config.output_format == RD_FRAME_RGBA32) {
            dst_linesize[0] = dec->config.width * 4;
        } else if (dec->config.output_format == RD_FRAME_BGR24 ||
                   dec->config.output_format == RD_FRAME_RGB24) {
            dst_linesize[0] = dec->config.width * 3;
        } else if (dec->config.output_format == RD_FRAME_NV12) {
            dst_linesize[0] = dec->config.width;
            dst_linesize[1] = dec->config.width;
        } else if (dec->config.output_format == RD_FRAME_I420) {
            dst_linesize[0] = dec->config.width;
            dst_linesize[1] = dec->config.width / 2;
            dst_linesize[2] = dec->config.width / 2;
        }

        sws_scale(dec->sws_ctx, (const uint8_t *const *)dec->frame->data, dec->frame->linesize,
                  0, dec->config.height, dst_data, dst_linesize);

        /* Build frame info */
        if (info_out) {
            info_out->width = dec->config.width;
            info_out->height = dec->config.height;
            info_out->format = dec->config.output_format;
            info_out->timestamp_us = get_timestamp_us();
            info_out->frame_number = dec->frame->pts;
            info_out->stride = dst_linesize[0];
            info_out->data_size = dec->output_buffer_size;
        }
        if (data_out) *data_out = dec->output_buffer;
        if (data_size_out) *data_size_out = dec->output_buffer_size;

        return 0;
    }

    return 0;
#else
    return -1;
#endif
}

void rd_decoder_flush(rd_decoder *dec) {
    if (!dec || !dec->initialized) return;

    if (dec->config.codec == RD_CODEC_RAW) {
        return;
    }

#if USE_FFMPEG
    avcodec_send_packet(dec->codec_ctx, NULL);
    while (avcodec_receive_frame(dec->codec_ctx, dec->frame) >= 0) {
        /* Process remaining frames */
        uint8_t *dst_data[4] = {dec->output_buffer, NULL, NULL, NULL};
        int dst_linesize[4] = {dec->frame->linesize[0], 0, 0, 0};

        AVPixelFormat dst_fmt;
        switch (dec->config.output_format) {
            case RD_FRAME_BGRA32: dst_fmt = AV_PIX_FMT_BGRA; break;
            case RD_FRAME_RGBA32: dst_fmt = AV_PIX_FMT_RGBA; break;
            case RD_FRAME_BGR24: dst_fmt = AV_PIX_FMT_BGR24; break;
            case RD_FRAME_RGB24: dst_fmt = AV_PIX_FMT_RGB24; break;
            case RD_FRAME_NV12: dst_fmt = AV_PIX_FMT_NV12; break;
            case RD_FRAME_I420: dst_fmt = AV_PIX_FMT_YUV420P; break;
            default: dst_fmt = AV_PIX_FMT_BGRA; break;
        }

        sws_scale(dec->sws_ctx, (const uint8_t *const *)dec->frame->data, dec->frame->linesize,
                  0, dec->config.height, dst_data, dst_linesize);

        if (dec->callback) {
            rd_frame_info info = {0};
            info.width = dec->config.width;
            info.height = dec->config.height;
            info.format = dec->config.output_format;
            info.frame_number = dec->frame->pts;
            info.stride = dec->frame->linesize[0];
            info.data_size = dec->output_buffer_size;

            dec->callback(&info, dec->output_buffer, dec->user_data);
        }
    }
    avcodec_flush_buffers(dec->codec_ctx);
#endif
}
