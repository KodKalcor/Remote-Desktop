#ifndef RD_SCREEN_H
#define RD_SCREEN_H

#include <stdint.h>
#include <stddef.h>

#ifdef _WIN32
#include <windows.h>
#include <dxgi1_2.h>
#include <d3d11.h>
#endif

/* Screen capture backend */
typedef enum rd_screen_backend {
    RD_SCREEN_AUTO = 0,
    RD_SCREEN_DXGI,      /* Windows 8+ Desktop Duplication API */
    RD_SCREEN_GDI,       /* Legacy GDI BitBlt */
    RD_SCREEN_DDRAW      /* DirectDraw (deprecated) */
} rd_screen_backend;

/* Screen frame format */
typedef enum rd_frame_format {
    RD_FRAME_BGRA32 = 0,  /* 32-bit BGRA */
    RD_FRAME_RGBA32,      /* 32-bit RGBA */
    RD_FRAME_BGR24,       /* 24-bit BGR */
    RD_FRAME_RGB24,       /* 24-bit RGB */
    RD_FRAME_NV12,        /* YUV 4:2:0 planar */
    RD_FRAME_I420         /* YUV 4:2:0 planar */
} rd_frame_format;

/* Frame metadata */
typedef struct rd_frame_info {
    uint32_t width;
    uint32_t height;
    rd_frame_format format;
    uint64_t timestamp_us;      /* Capture timestamp in microseconds */
    uint32_t frame_number;      /* Monotonically increasing frame number */
    uint32_t dirty_rect_count;  /* Number of dirty rectangles */
    struct {
        uint32_t x, y, width, height;
    } dirty_rects[16];          /* Changed regions (for delta encoding) */
    uint32_t stride;            /* Bytes per row */
    size_t data_size;           /* Total data size in bytes */
} rd_frame_info;

/* Screen capture context */
typedef struct rd_screen_capture rd_screen_capture;

/* Frame callback */
typedef void (*rd_frame_callback_fn)(const rd_frame_info *info, const void *data, void *user_data);

/* Monitor info */
typedef struct rd_monitor_info {
    int index;
    int x, y;
    int width, height;
    int is_primary;
    char name[64];
    float scale_factor;  /* DPI scaling */
} rd_monitor_info;

/* Configuration */
typedef struct rd_screen_config {
    rd_screen_backend preferred_backend;
    int monitor_index;          /* -1 for all monitors, >=0 for specific */
    rd_frame_format output_format;
    int target_fps;             /* Target frames per second */
    int enable_dirty_detection; /* Detect changed regions */
    int capture_cursor;         /* Include mouse cursor */
    int cursor_x, cursor_y;     /* Current cursor position (output) */
    rd_frame_callback_fn callback;
    void *user_data;
} rd_screen_config;

/* Initialize screen capture */
rd_screen_capture *rd_screen_create(const rd_screen_config *config);

/* Start capturing */
int rd_screen_start(rd_screen_capture *capture);

/* Stop capturing */
void rd_screen_stop(rd_screen_capture *capture);

/* Destroy capture context */
void rd_screen_destroy(rd_screen_capture *capture);

/* Get list of monitors */
int rd_screen_get_monitors(rd_monitor_info *monitors, int max_monitors);

/* Get current frame synchronously (blocking) */
int rd_screen_capture_frame(rd_screen_capture *capture, rd_frame_info *info, void *buffer, size_t buffer_size);

/* Set target FPS */
void rd_screen_set_fps(rd_screen_capture *capture, int fps);

/* Get backend in use */
rd_screen_backend rd_screen_get_backend(const rd_screen_capture *capture);

/* Force a keyframe (full frame) */
void rd_screen_request_keyframe(rd_screen_capture *capture);

#endif