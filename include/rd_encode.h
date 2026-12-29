#ifndef RD_ENCODE_H
#define RD_ENCODE_H

#include <stdint.h>
#include <stddef.h>
#include "rd_screen.h"

/* Video codec */
typedef enum rd_video_codec {
    RD_CODEC_H264 = 0,
    RD_CODEC_H265,
    RD_CODEC_VP8,
    RD_CODEC_VP9,
    RD_CODEC_AV1,
    RD_CODEC_RAW   /* Uncompressed BGRA32 passthrough (fallback) */
} rd_video_codec;

/* Encoder preset */
typedef enum rd_encoder_preset {
    RD_ENC_PRESET_ULTRAFAST = 0,
    RD_ENC_PRESET_SUPERFAST,
    RD_ENC_PRESET_VERYFAST,
    RD_ENC_PRESET_FASTER,
    RD_ENC_PRESET_FAST,
    RD_ENC_PRESET_MEDIUM,
    RD_ENC_PRESET_SLOW,
    RD_ENC_PRESET_SLOWER,
    RD_ENC_PRESET_VERYSLOW
} rd_encoder_preset;

/* Encoder tune */
typedef enum rd_encoder_tune {
    RD_ENC_TUNE_NONE = 0,
    RD_ENC_TUNE_FILM,
    RD_ENC_TUNE_ANIMATION,
    RD_ENC_TUNE_GRAIN,
    RD_ENC_TUNE_STILLIMAGE,
    RD_ENC_TUNE_FASTDECODE,
    RD_ENC_TUNE_ZEROLATENCY,
    RD_ENC_TUNE_PSNR,
    RD_ENC_TUNE_SSIM
} rd_encoder_tune;

/* Profile */
typedef enum rd_encoder_profile {
    RD_ENC_PROFILE_BASELINE = 0,
    RD_ENC_PROFILE_MAIN,
    RD_ENC_PROFILE_HIGH,
    RD_ENC_PROFILE_HIGH10,
    RD_ENC_PROFILE_HIGH422,
    RD_ENC_PROFILE_HIGH444
} rd_encoder_profile;

/* Rate control mode */
typedef enum rd_rc_mode {
    RD_RC_CQP = 0,      /* Constant QP */
    RD_RC_CRF,          /* Constant Rate Factor */
    RD_RC_ABR,          /* Average Bitrate */
    RD_RC_VBR,          /* Variable Bitrate */
    RD_RC_CBR           /* Constant Bitrate */
} rd_rc_mode;

/* Encoded frame type */
typedef enum rd_frame_type {
    RD_FRAME_AUTO = 0,
    RD_FRAME_IDR,       /* Keyframe (IDR) */
    RD_FRAME_I,         /* I-frame */
    RD_FRAME_P,         /* P-frame */
    RD_FRAME_B          /* B-frame */
} rd_frame_type;

/* Encoded packet */
typedef struct rd_encoded_packet {
    uint8_t *data;
    size_t size;
    size_t capacity;
    rd_frame_type frame_type;
    uint64_t timestamp_us;
    uint32_t frame_number;
    int is_keyframe;
    int64_t pts;        /* Presentation timestamp */
    int64_t dts;        /* Decoding timestamp */
} rd_encoded_packet;

/* Encoder configuration */
typedef struct rd_encoder_config {
    rd_video_codec codec;
    int width;
    int height;
    int fps_num;            /* Frame rate numerator */
    int fps_den;            /* Frame rate denominator */
    rd_frame_format input_format;
    rd_encoder_preset preset;
    rd_encoder_tune tune;
    rd_encoder_profile profile;
    rd_rc_mode rc_mode;
    int bitrate;            /* Target bitrate in kbps */
    int max_bitrate;        /* Max bitrate in kbps */
    int bufsize;            /* VBV buffer size in kbps */
    int crf;                /* Constant Rate Factor (0-51) */
    int qp;                 /* Constant QP (0-51) */
    int keyint_min;         /* Minimum GOP size */
    int keyint_max;         /* Maximum GOP size */
    int bframes;            /* Number of B-frames */
    int ref_frames;         /* Reference frames */
    int threads;            /* Encoding threads (0 = auto) */
    int zerolatency;        /* Zero latency mode */
    int repeat_headers;     /* Repeat SPS/PPS before each IDR */
    int audit;              /* Enable encoder audit */
} rd_encoder_config;

/* Encoder context */
typedef struct rd_encoder rd_encoder;

/* Encoder callback */
typedef void (*rd_encoder_callback_fn)(const rd_encoded_packet *packet, void *user_data);

/** Default configuration */
void rd_encoder_config_default(rd_encoder_config *config);

/* Create encoder */
rd_encoder *rd_encoder_create(const rd_encoder_config *config);

/* Destroy encoder */
void rd_encoder_destroy(rd_encoder *encoder);

/* Encode a frame: returns encoded packet (NULL on failure/no codec) */
/* RD_CODEC_RAW takes BGRA32 rows. A zero stride selects tightly packed rows. */
[[nodiscard]] rd_encoded_packet *rd_encoder_encode(rd_encoder *encoder, const void *frame_data, int width, int height, int stride);

/* Free an encoded packet */
void rd_encoder_packet_free(rd_encoded_packet *packet);

/* Force keyframe on next encode */
void rd_encoder_force_keyframe(rd_encoder *encoder);

/* Change bitrate on the fly */
int rd_encoder_set_bitrate(rd_encoder *encoder, int bitrate_kbps);

/* Get encoder stats */
typedef struct rd_encoder_stats {
    uint64_t frames_encoded;
    uint64_t total_bytes;
    uint64_t total_time_us;
    double avg_fps;
    double avg_bitrate_kbps;
    int last_qp;
    int last_frame_type;
} rd_encoder_stats;

void rd_encoder_get_stats(const rd_encoder *encoder, rd_encoder_stats *stats);

/* Reset stats */
void rd_encoder_reset_stats(rd_encoder *encoder);

/* Packet management */
rd_encoded_packet *rd_packet_alloc(size_t capacity);
void rd_packet_free(rd_encoded_packet *packet);
int rd_packet_reserve(rd_encoded_packet *packet, size_t capacity);

/* Decoder (for client side) */
typedef struct rd_decoder rd_decoder;

typedef struct rd_decoder_config {
    rd_video_codec codec;
    int width;
    int height;
    rd_frame_format output_format;
    int threads;
    int low_latency;
} rd_decoder_config;

/* Default decoder configuration */
void rd_decoder_config_default(rd_decoder_config *config);

rd_decoder *rd_decoder_create(const rd_decoder_config *config);
void rd_decoder_destroy(rd_decoder *decoder);
int rd_decoder_decode(rd_decoder *decoder, const uint8_t *data, size_t size,
                     rd_frame_info *info_out, uint8_t **data_out, size_t *data_size_out);
void rd_decoder_flush(rd_decoder *decoder);

#endif
