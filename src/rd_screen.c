#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0603
#endif
#ifndef WINVER
#define WINVER 0x0603
#endif
#endif

#include "rd_screen.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <time.h>

#ifdef _WIN32
#include <windows.h>
#include <dxgi1_2.h>
#include <dxgi1_3.h>
#include <d3d11.h>
#include <d3d11_1.h>

#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "user32.lib")

/* DXGI Desktop Duplication context */
typedef struct rd_dxgi_context {
    IDXGIFactory2 *factory;
    IDXGIAdapter1 *adapter;
    ID3D11Device *device;
    ID3D11DeviceContext *context;
    IDXGIOutput1 *output;
    IDXGIOutputDuplication *duplication;
    ID3D11Texture2D *staging_texture;
    D3D11_TEXTURE2D_DESC tex_desc;
    rd_frame_info last_frame_info;
    uint8_t *frame_buffer;
    size_t frame_buffer_size;
    int monitor_index;
    int initialized;
} rd_dxgi_context;

/* GDI capture context */
typedef struct rd_gdi_context {
    HDC screen_dc;
    HDC mem_dc;
    HBITMAP bitmap;
    HBITMAP old_bitmap;
    BITMAPINFO bmi;
    void *bits;
    int width, height;
    int origin_x, origin_y;
    int monitor_index;
    int initialized;
} rd_gdi_context;

/* Internal screen capture structure */
struct rd_screen_capture {
    rd_screen_backend backend;
    rd_screen_config config;
    union {
        rd_dxgi_context dxgi;
        rd_gdi_context gdi;
    } ctx;
    HANDLE capture_thread;
    DWORD capture_thread_id;
    volatile int running;
    volatile int stop_requested;
    uint32_t frame_counter;
    uint64_t last_frame_time;
    CRITICAL_SECTION frame_lock;
    uint8_t *prev_frame;
    size_t prev_frame_size;
};

/* Forward declarations */
static int dxgi_init(rd_screen_capture *capture);
static void dxgi_cleanup(rd_screen_capture *capture);
static int dxgi_capture_frame(rd_screen_capture *capture, rd_frame_info *info, void *buffer, size_t buffer_size);
static int dxgi_start(rd_screen_capture *capture);
static void dxgi_stop(rd_screen_capture *capture);

static int gdi_init(rd_screen_capture *capture);
static void gdi_cleanup(rd_screen_capture *capture);
static int gdi_capture_frame(rd_screen_capture *capture, rd_frame_info *info, void *buffer, size_t buffer_size);
static int gdi_start(rd_screen_capture *capture);
static void gdi_stop(rd_screen_capture *capture);

static DWORD WINAPI capture_thread_proc(LPVOID arg);
static void compute_dirty_regions(const uint8_t *prev, const uint8_t *curr,
                                   uint32_t width, uint32_t height, uint32_t stride,
                                   rd_frame_info *info);
static uint64_t get_timestamp_us(void);
static void rgb_to_bgra(const uint8_t *src, uint8_t *dst, int width, int height, int src_stride, int dst_stride);

/* Get monitor list */
int rd_screen_get_monitors(rd_monitor_info *monitors, int max_monitors) {
    int count = 0;
    DISPLAY_DEVICE dd = {0};
    dd.cb = sizeof(dd);

    for (DWORD i = 0; EnumDisplayDevices(NULL, i, &dd, 0) && count < max_monitors; i++) {
        if (dd.StateFlags & DISPLAY_DEVICE_ACTIVE) {
            DEVMODE dm = {0};
            dm.dmSize = sizeof(dm);
            if (EnumDisplaySettings(dd.DeviceName, ENUM_CURRENT_SETTINGS, &dm)) {
                monitors[count].index = count;
                monitors[count].x = dm.dmPosition.x;
                monitors[count].y = dm.dmPosition.y;
                monitors[count].width = dm.dmPelsWidth;
                monitors[count].height = dm.dmPelsHeight;
                monitors[count].is_primary = (dd.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) != 0;
                strncpy(monitors[count].name, dd.DeviceString, sizeof(monitors[count].name) - 1);
                monitors[count].name[sizeof(monitors[count].name) - 1] = '\0';

                /* Get DPI scaling */
                HDC hdc = CreateDC(dd.DeviceName, NULL, NULL, NULL);
                if (hdc) {
                    int dpi_x = GetDeviceCaps(hdc, LOGPIXELSX);
                    monitors[count].scale_factor = dpi_x / 96.0f;
                    DeleteDC(hdc);
                } else {
                    monitors[count].scale_factor = 1.0f;
                }
                count++;
            }
        }
    }
    return count;
}

/* Create screen capture context */
rd_screen_capture *rd_screen_create(const rd_screen_config *config) {
    if (!config) return NULL;

    rd_screen_capture *capture = calloc(1, sizeof(rd_screen_capture));
    if (!capture) return NULL;

    capture->config = *config;
    capture->backend = config->preferred_backend;
    capture->frame_counter = 0;
    InitializeCriticalSection(&capture->frame_lock);

    /* Auto-detect backend */
    if (capture->backend == RD_SCREEN_AUTO) {
        /* Try DXGI first on Windows 8+ */
        OSVERSIONINFOEX osvi = {0};
        osvi.dwOSVersionInfoSize = sizeof(osvi);
        osvi.dwMajorVersion = 6;
        osvi.dwMinorVersion = 2;  /* Windows 8 */
        DWORDLONG condition = VerSetConditionMask(0, VER_MAJORVERSION, VER_GREATER_EQUAL);
        condition = VerSetConditionMask(condition, VER_MINORVERSION, VER_GREATER_EQUAL);

        if (VerifyVersionInfo(&osvi, VER_MAJORVERSION | VER_MINORVERSION, condition)) {
            capture->backend = RD_SCREEN_DXGI;
        } else {
            capture->backend = RD_SCREEN_GDI;
        }
    }

    int ret = -1;
    switch (capture->backend) {
        case RD_SCREEN_DXGI:
            ret = dxgi_init(capture);
            if (ret != 0) {
                printf("[SCREEN] DXGI init failed, falling back to GDI\n");
                dxgi_cleanup(capture);
                capture->backend = RD_SCREEN_GDI;
                ret = gdi_init(capture);
            }
            break;
        case RD_SCREEN_GDI:
            ret = gdi_init(capture);
            break;
        default:
            ret = -1;
    }

    if (ret != 0) {
        DeleteCriticalSection(&capture->frame_lock);
        free(capture);
        return NULL;
    }

    return capture;
}

/* Initialize DXGI Desktop Duplication */
static int dxgi_init(rd_screen_capture *capture) {
    rd_dxgi_context *ctx = &capture->ctx.dxgi;
    HRESULT hr;
    int monitor_idx = capture->config.monitor_index >= 0 ? capture->config.monitor_index : 0;

    /* Create DXGI Factory */
    hr = CreateDXGIFactory2(0, &IID_IDXGIFactory2, (void **)&ctx->factory);
    if (FAILED(hr)) {
        fprintf(stderr, "[SCREEN] CreateDXGIFactory2 failed: 0x%08X\n", hr);
        return -1;
    }

    /* Enumerate adapters */
    IDXGIAdapter1 *adapter = NULL;
    for (UINT i = 0; ctx->factory->lpVtbl->EnumAdapters1(ctx->factory, i, &adapter) != DXGI_ERROR_NOT_FOUND; i++) {
        DXGI_ADAPTER_DESC1 desc;
        adapter->lpVtbl->GetDesc1(adapter, &desc);
        if (!(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) {
            break;
        }
        adapter->lpVtbl->Release(adapter);
        adapter = NULL;
    }

    if (!adapter) {
        fprintf(stderr, "[SCREEN] No suitable adapter found\n");
        return -1;
    }
    ctx->adapter = adapter;

    /* Create D3D11 Device */
    D3D_FEATURE_LEVEL feature_levels[] = {
        D3D_FEATURE_LEVEL_11_1,
        D3D_FEATURE_LEVEL_11_0,
        D3D_FEATURE_LEVEL_10_1,
        D3D_FEATURE_LEVEL_10_0
    };
    D3D_FEATURE_LEVEL fl;
    hr = D3D11CreateDevice((IDXGIAdapter *)adapter, D3D_DRIVER_TYPE_UNKNOWN, NULL, 0,
                           feature_levels, ARRAYSIZE(feature_levels),
                           D3D11_SDK_VERSION, &ctx->device, &fl, &ctx->context);
    if (FAILED(hr)) {
        fprintf(stderr, "[SCREEN] D3D11CreateDevice failed: 0x%08X\n", hr);
        return -1;
    }

    /* Get output (monitor) */
    IDXGIOutput *output = NULL;
    hr = adapter->lpVtbl->EnumOutputs(adapter, monitor_idx, &output);
    if (FAILED(hr)) {
        fprintf(stderr, "[SCREEN] EnumOutputs failed for monitor %d: 0x%08X\n", monitor_idx, hr);
        return -1;
    }

    /* Query for Output1 interface */
    hr = output->lpVtbl->QueryInterface(output, &IID_IDXGIOutput1, (void **)&ctx->output);
    output->lpVtbl->Release(output);
    if (FAILED(hr)) {
        fprintf(stderr, "[SCREEN] QueryInterface IDXGIOutput1 failed: 0x%08X\n", hr);
        return -1;
    }

    /* Create Desktop Duplication */
    hr = ctx->output->lpVtbl->DuplicateOutput(ctx->output, (IUnknown *)ctx->device, &ctx->duplication);
    if (FAILED(hr)) {
        fprintf(stderr, "[SCREEN] DuplicateOutput failed: 0x%08X\n", hr);
        return -1;
    }

    /* Get output description for dimensions */
    DXGI_OUTPUT_DESC output_desc;
    ctx->output->lpVtbl->GetDesc(ctx->output, &output_desc);
    int width = output_desc.DesktopCoordinates.right - output_desc.DesktopCoordinates.left;
    int height = output_desc.DesktopCoordinates.bottom - output_desc.DesktopCoordinates.top;

    /* Create staging texture for CPU readback */
    D3D11_TEXTURE2D_DESC tex_desc = {0};
    tex_desc.Width = width;
    tex_desc.Height = height;
    tex_desc.MipLevels = 1;
    tex_desc.ArraySize = 1;
    tex_desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    tex_desc.SampleDesc.Count = 1;
    tex_desc.Usage = D3D11_USAGE_STAGING;
    tex_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    tex_desc.BindFlags = 0;

    hr = ctx->device->lpVtbl->CreateTexture2D(ctx->device, &tex_desc, NULL, &ctx->staging_texture);
    if (FAILED(hr)) {
        fprintf(stderr, "[SCREEN] CreateTexture2D (staging) failed: 0x%08X\n", hr);
        return -1;
    }
    ctx->tex_desc = tex_desc;

    /* Allocate frame buffer */
    size_t buffer_size = width * height * 4;  /* BGRA32 */
    ctx->frame_buffer = malloc(buffer_size);
    if (!ctx->frame_buffer) {
        fprintf(stderr, "[SCREEN] Failed to allocate frame buffer\n");
        return -1;
    }
    ctx->frame_buffer_size = buffer_size;

    ctx->monitor_index = monitor_idx;
    ctx->initialized = 1;

    printf("[SCREEN] DXGI initialized: %dx%d @ monitor %d\n", width, height, monitor_idx);
    return 0;
}

static void dxgi_cleanup(rd_screen_capture *capture) {
    rd_dxgi_context *ctx = &capture->ctx.dxgi;
    if (ctx->staging_texture) ctx->staging_texture->lpVtbl->Release(ctx->staging_texture);
    if (ctx->duplication) ctx->duplication->lpVtbl->Release(ctx->duplication);
    if (ctx->output) ctx->output->lpVtbl->Release(ctx->output);
    if (ctx->context) ctx->context->lpVtbl->Release(ctx->context);
    if (ctx->device) ctx->device->lpVtbl->Release(ctx->device);
    if (ctx->adapter) ctx->adapter->lpVtbl->Release(ctx->adapter);
    if (ctx->factory) ctx->factory->lpVtbl->Release(ctx->factory);
    free(ctx->frame_buffer);
    memset(ctx, 0, sizeof(*ctx));
}

static int dxgi_capture_frame(rd_screen_capture *capture, rd_frame_info *info, void *buffer, size_t buffer_size) {
    rd_dxgi_context *ctx = &capture->ctx.dxgi;
    if (!ctx->initialized) return -1;

    IDXGIResource *desktop_resource = NULL;
    DXGI_OUTDUPL_FRAME_INFO frame_info = {0};
    HRESULT hr;

    /* Acquire next frame */
    hr = ctx->duplication->lpVtbl->AcquireNextFrame(ctx->duplication, 100, &frame_info, &desktop_resource);
    if (hr == DXGI_ERROR_WAIT_TIMEOUT) {
        return 1;  /* No new frame */
    }
    if (FAILED(hr)) {
        if (hr == DXGI_ERROR_ACCESS_LOST || hr == DXGI_ERROR_INVALID_CALL) {
            /* Session lost, need to reinitialize */
            fprintf(stderr, "[SCREEN] DXGI session lost, reinitializing...\n");
            dxgi_cleanup(capture);
            dxgi_init(capture);
        }
        return -1;
    }

    /* Get the texture */
    ID3D11Texture2D *acquired_texture = NULL;
    hr = desktop_resource->lpVtbl->QueryInterface(desktop_resource, &IID_ID3D11Texture2D, (void **)&acquired_texture);
    desktop_resource->lpVtbl->Release(desktop_resource);
    if (FAILED(hr)) {
        fprintf(stderr, "[SCREEN] QueryInterface ID3D11Texture2D failed: 0x%08X\n", hr);
        return -1;
    }

    /* Copy to staging texture */
    ctx->context->lpVtbl->CopyResource(ctx->context, (ID3D11Resource *)ctx->staging_texture, (ID3D11Resource *)acquired_texture);
    acquired_texture->lpVtbl->Release(acquired_texture);

    /* Map staging texture */
    D3D11_MAPPED_SUBRESOURCE mapped;
    hr = ctx->context->lpVtbl->Map(ctx->context, (ID3D11Resource *)ctx->staging_texture, 0, D3D11_MAP_READ, 0, &mapped);
    if (FAILED(hr)) {
        fprintf(stderr, "[SCREEN] Map failed: 0x%08X\n", hr);
        ctx->duplication->lpVtbl->ReleaseFrame(ctx->duplication);
        return -1;
    }

    /* Convert to output format */
    uint8_t *dst = buffer ? buffer : ctx->frame_buffer;
    size_t dst_size = buffer ? buffer_size : ctx->frame_buffer_size;
    size_t required_size = ctx->tex_desc.Width * ctx->tex_desc.Height * 4;

    if (dst_size < required_size) {
        ctx->context->lpVtbl->Unmap(ctx->context, (ID3D11Resource *)ctx->staging_texture, 0);
        ctx->duplication->lpVtbl->ReleaseFrame(ctx->duplication);
        return -1;
    }

    /* Copy rows (handle stride differences) */
    const uint8_t *src = (const uint8_t *)mapped.pData;
    UINT src_stride = mapped.RowPitch;
    UINT dst_stride = ctx->tex_desc.Width * 4;

    for (UINT y = 0; y < ctx->tex_desc.Height; y++) {
        memcpy(dst + y * dst_stride, src + y * src_stride, dst_stride);
    }

    ctx->context->lpVtbl->Unmap(ctx->context, (ID3D11Resource *)ctx->staging_texture, 0);

    /* Release frame */
    ctx->duplication->lpVtbl->ReleaseFrame(ctx->duplication);

    /* Fill frame info */
    if (info) {
        info->width = ctx->tex_desc.Width;
        info->height = ctx->tex_desc.Height;
        info->format = RD_FRAME_BGRA32;
        info->timestamp_us = get_timestamp_us();
        info->frame_number = capture->frame_counter++;
        info->stride = dst_stride;
        info->data_size = required_size;
        info->dirty_rect_count = 0;

        /* Compute dirty regions if enabled */
        if (capture->config.enable_dirty_detection && capture->prev_frame) {
            compute_dirty_regions(capture->prev_frame, dst, info->width, info->height, info->stride, info);
        }

        /* Save current frame for next comparison */
        EnterCriticalSection(&capture->frame_lock);
        if (!capture->prev_frame || capture->prev_frame_size < required_size) {
            free(capture->prev_frame);
            capture->prev_frame = malloc(required_size);
            capture->prev_frame_size = required_size;
        }
        if (capture->prev_frame) {
            memcpy(capture->prev_frame, dst, required_size);
        }
        LeaveCriticalSection(&capture->frame_lock);
    }

    return 0;
}

static int dxgi_start(rd_screen_capture *capture) {
    capture->running = 1;
    capture->stop_requested = 0;
    capture->capture_thread = CreateThread(NULL, 0, capture_thread_proc, capture, 0, &capture->capture_thread_id);
    if (!capture->capture_thread) {
        capture->running = 0;
        return -1;
    }
    return 0;
}

static void dxgi_stop(rd_screen_capture *capture) {
    capture->stop_requested = 1;
    if (capture->capture_thread) {
        WaitForSingleObject(capture->capture_thread, 5000);
        CloseHandle(capture->capture_thread);
        capture->capture_thread = NULL;
    }
    capture->running = 0;
}

/* Initialize GDI capture */
static int gdi_init(rd_screen_capture *capture) {
    rd_gdi_context *ctx = &capture->ctx.gdi;
    int monitor_idx = capture->config.monitor_index >= 0 ? capture->config.monitor_index : 0;

    /* Get monitor info */
    rd_monitor_info monitors[16];
    int count = rd_screen_get_monitors(monitors, 16);
    int x = 0, y = 0;
    int width = GetSystemMetrics(SM_CXSCREEN);
    int height = GetSystemMetrics(SM_CYSCREEN);
    if (count > 0) {
        if (monitor_idx >= count) monitor_idx = 0;
        x = monitors[monitor_idx].x;
        y = monitors[monitor_idx].y;
        width = monitors[monitor_idx].width;
        height = monitors[monitor_idx].height;
    } else {
        monitor_idx = 0;
    }

    if (width <= 0 || height <= 0) {
        fprintf(stderr, "[SCREEN] Invalid display dimensions %dx%d\n", width, height);
        return -1;
    }

    ctx->screen_dc = CreateDC("DISPLAY", NULL, NULL, NULL);
    if (!ctx->screen_dc) {
        fprintf(stderr, "[SCREEN] CreateDC failed\n");
        return -1;
    }

    ctx->mem_dc = CreateCompatibleDC(ctx->screen_dc);
    if (!ctx->mem_dc) {
        fprintf(stderr, "[SCREEN] CreateCompatibleDC failed\n");
        DeleteDC(ctx->screen_dc);
        return -1;
    }

    /* Create 32-bit bitmap */
    memset(&ctx->bmi, 0, sizeof(ctx->bmi));
    ctx->bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    ctx->bmi.bmiHeader.biWidth = width;
    ctx->bmi.bmiHeader.biHeight = -height;  /* Top-down DIB */
    ctx->bmi.bmiHeader.biPlanes = 1;
    ctx->bmi.bmiHeader.biBitCount = 32;
    ctx->bmi.bmiHeader.biCompression = BI_RGB;

    ctx->bitmap = CreateDIBSection(ctx->screen_dc, &ctx->bmi, DIB_RGB_COLORS, &ctx->bits, NULL, 0);
    if (!ctx->bitmap) {
        fprintf(stderr, "[SCREEN] CreateDIBSection failed\n");
        DeleteDC(ctx->mem_dc);
        DeleteDC(ctx->screen_dc);
        return -1;
    }

    ctx->old_bitmap = SelectObject(ctx->mem_dc, ctx->bitmap);
    ctx->width = width;
    ctx->height = height;
    ctx->origin_x = x;
    ctx->origin_y = y;
    ctx->monitor_index = monitor_idx;
    ctx->initialized = 1;

    printf("[SCREEN] GDI initialized: %dx%d @ monitor %d\n", width, height, monitor_idx);
    return 0;
}

static void gdi_cleanup(rd_screen_capture *capture) {
    rd_gdi_context *ctx = &capture->ctx.gdi;
    if (ctx->mem_dc) {
        if (ctx->old_bitmap) SelectObject(ctx->mem_dc, ctx->old_bitmap);
        DeleteDC(ctx->mem_dc);
    }
    if (ctx->bitmap) DeleteObject(ctx->bitmap);
    if (ctx->screen_dc) DeleteDC(ctx->screen_dc);
    memset(ctx, 0, sizeof(*ctx));
}

static int gdi_capture_frame(rd_screen_capture *capture, rd_frame_info *info, void *buffer, size_t buffer_size) {
    rd_gdi_context *ctx = &capture->ctx.gdi;
    if (!ctx->initialized) return -1;

    /* BitBlt from the selected monitor's virtual-screen origin to memory DC */
    if (!BitBlt(ctx->mem_dc, 0, 0, ctx->width, ctx->height,
                ctx->screen_dc, ctx->origin_x, ctx->origin_y, SRCCOPY | CAPTUREBLT)) {
        return -1;
    }

    if (capture->config.capture_cursor) {
        CURSORINFO ci = { .cbSize = sizeof(ci) };
        ICONINFO ii = {0};
        if (GetCursorInfo(&ci) && (ci.flags & CURSOR_SHOWING) && GetIconInfo(ci.hCursor, &ii)) {
            DrawIconEx(ctx->mem_dc, ci.ptScreenPos.x - ctx->origin_x - (int)ii.xHotspot,
                       ci.ptScreenPos.y - ctx->origin_y - (int)ii.yHotspot, ci.hCursor,
                       0, 0, 0, NULL, DI_NORMAL);
            if (ii.hbmColor) DeleteObject(ii.hbmColor);
            if (ii.hbmMask) DeleteObject(ii.hbmMask);
        }
    }
    GdiFlush();
    size_t required_size = (size_t)ctx->width * ctx->height * 4;
    if (buffer && buffer_size < required_size) return -1;
    uint8_t *dst = buffer ? buffer : ctx->bits;
    if (buffer) memcpy(buffer, ctx->bits, required_size);

    if (info) {
        info->width = ctx->width;
        info->height = ctx->height;
        info->format = RD_FRAME_BGRA32;
        info->timestamp_us = get_timestamp_us();
        info->frame_number = capture->frame_counter++;
        info->stride = ctx->width * 4;
        info->data_size = required_size;
        info->dirty_rect_count = 0;

        if (!capture->config.enable_dirty_detection) return 0;
        if (capture->prev_frame) {
            compute_dirty_regions(capture->prev_frame, dst, info->width, info->height, info->stride, info);
        }

        EnterCriticalSection(&capture->frame_lock);
        if (!capture->prev_frame || capture->prev_frame_size < required_size) {
            free(capture->prev_frame);
            capture->prev_frame = malloc(required_size);
            capture->prev_frame_size = required_size;
        }
        if (capture->prev_frame) {
            memcpy(capture->prev_frame, dst, required_size);
        }
        LeaveCriticalSection(&capture->frame_lock);
    }

    return 0;
}

static int gdi_start(rd_screen_capture *capture) {
    capture->running = 1;
    capture->stop_requested = 0;
    capture->capture_thread = CreateThread(NULL, 0, capture_thread_proc, capture, 0, &capture->capture_thread_id);
    if (!capture->capture_thread) {
        capture->running = 0;
        return -1;
    }
    return 0;
}

static void gdi_stop(rd_screen_capture *capture) {
    capture->stop_requested = 1;
    if (capture->capture_thread) {
        WaitForSingleObject(capture->capture_thread, 5000);
        CloseHandle(capture->capture_thread);
        capture->capture_thread = NULL;
    }
    capture->running = 0;
}

/* Capture thread procedure */
static DWORD WINAPI capture_thread_proc(LPVOID arg) {
    rd_screen_capture *capture = (rd_screen_capture *)arg;
    int frame_interval_ms = 1000 / (capture->config.target_fps > 0 ? capture->config.target_fps : 30);

    while (!capture->stop_requested) {
        uint64_t start = get_timestamp_us();

        rd_frame_info info;
        int ret = -1;
        switch (capture->backend) {
            case RD_SCREEN_DXGI:
                ret = dxgi_capture_frame(capture, &info, NULL, 0);
                break;
            case RD_SCREEN_GDI:
                ret = gdi_capture_frame(capture, &info, NULL, 0);
                break;
        }

        if (ret == 0 && capture->config.callback) {
            /* Get the frame data from internal buffer */
            void *frame_data = NULL;
            size_t frame_size = info.data_size;
            switch (capture->backend) {
                case RD_SCREEN_DXGI:
                    frame_data = capture->ctx.dxgi.frame_buffer;
                    break;
                case RD_SCREEN_GDI:
                    frame_data = capture->ctx.gdi.bits;
                    break;
            }
            if (frame_data) {
                capture->config.callback(&info, frame_data, capture->config.user_data);
            }
        }

        uint64_t elapsed = get_timestamp_us() - start;
        uint64_t target_us = frame_interval_ms * 1000;
        if (elapsed < target_us) {
            Sleep((DWORD)((target_us - elapsed) / 1000));
        }
    }
    return 0;
}

/* Public API */
int rd_screen_start(rd_screen_capture *capture) {
    if (!capture || capture->running) return -1;
    switch (capture->backend) {
        case RD_SCREEN_DXGI: return dxgi_start(capture);
        case RD_SCREEN_GDI: return gdi_start(capture);
        default: return -1;
    }
}

void rd_screen_stop(rd_screen_capture *capture) {
    if (!capture || !capture->running) return;
    switch (capture->backend) {
        case RD_SCREEN_DXGI: dxgi_stop(capture); break;
        case RD_SCREEN_GDI: gdi_stop(capture); break;
    }
}

void rd_screen_destroy(rd_screen_capture *capture) {
    if (!capture) return;
    rd_screen_stop(capture);
    switch (capture->backend) {
        case RD_SCREEN_DXGI: dxgi_cleanup(capture); break;
        case RD_SCREEN_GDI: gdi_cleanup(capture); break;
    }
    free(capture->prev_frame);
    DeleteCriticalSection(&capture->frame_lock);
    free(capture);
}

int rd_screen_capture_frame(rd_screen_capture *capture, rd_frame_info *info, void *buffer, size_t buffer_size) {
    if (!capture) return -1;
    switch (capture->backend) {
        case RD_SCREEN_DXGI: return dxgi_capture_frame(capture, info, buffer, buffer_size);
        case RD_SCREEN_GDI: return gdi_capture_frame(capture, info, buffer, buffer_size);
        default: return -1;
    }
}

void rd_screen_set_fps(rd_screen_capture *capture, int fps) {
    if (capture && fps > 0) {
        capture->config.target_fps = fps;
    }
}

rd_screen_backend rd_screen_get_backend(const rd_screen_capture *capture) {
    return capture ? capture->backend : RD_SCREEN_AUTO;
}

void rd_screen_request_keyframe(rd_screen_capture *capture) {
    if (capture) {
        free(capture->prev_frame);
        capture->prev_frame = NULL;
        capture->prev_frame_size = 0;
    }
}

/* Utility functions */
static uint64_t get_timestamp_us(void) {
    LARGE_INTEGER freq, counter;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&counter);
    return (counter.QuadPart * 1000000ULL) / freq.QuadPart;
}

static void compute_dirty_regions(const uint8_t *prev, const uint8_t *curr,
                                   uint32_t width, uint32_t height, uint32_t stride,
                                   rd_frame_info *info) {
    /* Simple dirty region detection: divide into 16x16 blocks */
    const int block_size = 16;
    int blocks_x = (width + block_size - 1) / block_size;
    int blocks_y = (height + block_size - 1) / block_size;

    info->dirty_rect_count = 0;

    for (int by = 0; by < blocks_y && info->dirty_rect_count < 16; by++) {
        for (int bx = 0; bx < blocks_x && info->dirty_rect_count < 16; bx++) {
            int x = bx * block_size;
            int y = by * block_size;
            int w = (x + block_size > width) ? width - x : block_size;
            int h = (y + block_size > height) ? height - y : block_size;

            int changed = 0;
            for (int row = 0; row < h && !changed; row++) {
                const uint8_t *p = prev + (y + row) * stride + x * 4;
                const uint8_t *c = curr + (y + row) * stride + x * 4;
                if (memcmp(p, c, w * 4) != 0) {
                    changed = 1;
                }
            }

            if (changed) {
                info->dirty_rects[info->dirty_rect_count].x = x;
                info->dirty_rects[info->dirty_rect_count].y = y;
                info->dirty_rects[info->dirty_rect_count].width = w;
                info->dirty_rects[info->dirty_rect_count].height = h;
                info->dirty_rect_count++;
            }
        }
    }
}

static void rgb_to_bgra(const uint8_t *src, uint8_t *dst, int width, int height, int src_stride, int dst_stride) {
    for (int y = 0; y < height; y++) {
        const uint8_t *s = src + y * src_stride;
        uint8_t *d = dst + y * dst_stride;
        for (int x = 0; x < width; x++) {
            d[0] = s[2];  /* B */
            d[1] = s[1];  /* G */
            d[2] = s[0];  /* R */
            d[3] = 255;   /* A */
            s += 3;
            d += 4;
        }
    }
}

#else  /* Non-Windows stub */

struct rd_screen_capture {
    int dummy;
};

rd_screen_capture *rd_screen_create(const rd_screen_config *config) { return NULL; }
int rd_screen_start(rd_screen_capture *capture) { return -1; }
void rd_screen_stop(rd_screen_capture *capture) {}
void rd_screen_destroy(rd_screen_capture *capture) { free(capture); }
int rd_screen_get_monitors(rd_monitor_info *monitors, int max_monitors) { return 0; }
int rd_screen_capture_frame(rd_screen_capture *capture, rd_frame_info *info, void *buffer, size_t buffer_size) { return -1; }
void rd_screen_set_fps(rd_screen_capture *capture, int fps) {}
rd_screen_backend rd_screen_get_backend(const rd_screen_capture *capture) { return RD_SCREEN_AUTO; }
void rd_screen_request_keyframe(rd_screen_capture *capture) {}

#endif
