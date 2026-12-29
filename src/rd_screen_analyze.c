/*
 * rd_screen_analyze.c - Screen/window/process/UI analysis for the AI SDK.
 *
 * C23, Windows. Provides:
 *   - visible window enumeration (EnumWindows)
 *   - process enumeration (Toolhelp32 + PSAPI)
 *   - foreground window title
 *   - UI tree of the foreground window (pure Win32 EnumWindows, no COM)
 *   - screen summary assembly for LLM context
 *
 * OCR is a metadata stub (swap in WinRT Media.Ocr or Tesseract later).
 */

#include "rd_screen_analyze.h"

#define WIN32_LEAN_AND_MEAN
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include <windows.h>
#include <tlhelp32.h>
#include <psapi.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef HAVE_TESSERACT
/* Tesseract OCR - link with libtesseract and liblept */
#include <tesseract/capi.h>
#include <leptonica/allheaders.h>
#endif


/* ============================================================================
 * Windows
 * ========================================================================== */

typedef struct enum_ctx {
    rd_window_info *list;
    int index;
    int max;
    HWND fg_hwnd;
} enum_ctx;

static BOOL CALLBACK enum_proc(HWND hwnd, LPARAM lparam) {
    enum_ctx *ctx = (enum_ctx *)lparam;
    if (!IsWindowVisible(hwnd)) return TRUE;

    char title[256] = {};
    if (GetWindowTextA(hwnd, title, sizeof(title)) == 0) return TRUE;
    if (ctx->index >= ctx->max) return FALSE;

    RECT rect;
    if (!GetWindowRect(hwnd, &rect)) return TRUE;

    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);

    char class_name[128] = {};
    GetClassNameA(hwnd, class_name, sizeof(class_name));

    rd_window_info *w = &ctx->list[ctx->index++];
    memset(w, 0, sizeof(*w));
    w->pid = pid;
    w->hwnd_value = (uint32_t)(uintptr_t)hwnd;
    w->x = rect.left;
    w->y = rect.top;
    w->width = rect.right - rect.left;
    w->height = rect.bottom - rect.top;
    w->is_visible = 1;
    w->is_foreground = (hwnd == ctx->fg_hwnd);
    static_assert(sizeof(w->title) == sizeof(title));
    static_assert(sizeof(w->class_name) == sizeof(class_name));
    memcpy(w->title, title, sizeof(title));
    memcpy(w->class_name, class_name, sizeof(class_name));
    return TRUE;
}

int rd_screen_analyze_get_windows(rd_window_info *windows, int max_count) {
    if (!windows || max_count <= 0) return 0;
    enum_ctx ctx = { .list = windows, .index = 0, .max = max_count,
                     .fg_hwnd = GetForegroundWindow() };
    EnumWindows(enum_proc, (LPARAM)&ctx);
    return ctx.index;
}

/* ============================================================================
 * Processes
 * ========================================================================== */

int rd_screen_analyze_get_processes(rd_process_info *processes, int max_count) {
    if (!processes || max_count <= 0) return 0;

    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;

    PROCESSENTRY32W pe32;
    pe32.dwSize = sizeof(pe32);

    int count = 0;
    if (Process32FirstW(snap, &pe32)) {
        do {
            if (count >= max_count) break;
            rd_process_info *p = &processes[count++];
            memset(p, 0, sizeof(*p));
            p->pid = pe32.th32ProcessID;

            if (!WideCharToMultiByte(CP_UTF8, 0, pe32.szExeFile, -1,
                                     p->name, sizeof(p->name), nullptr, nullptr)) {
                p->name[0] = '\0';
            }

            HANDLE hProc = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ,
                                       FALSE, pe32.th32ProcessID);
            if (hProc) {
                PROCESS_MEMORY_COUNTERS_EX pmc;
                if (GetProcessMemoryInfo(hProc, (PPROCESS_MEMORY_COUNTERS)&pmc, sizeof(pmc))) {
                    p->working_set_kb = (uint64_t)(pmc.WorkingSetSize >> 10);
                }
                CloseHandle(hProc);
            }
        } while (Process32NextW(snap, &pe32));
    }
    CloseHandle(snap);
    return count;
}

/* ============================================================================
 * Foreground title
 * ========================================================================== */

int rd_screen_analyze_get_active_title(char *buffer, size_t size) {
    if (!buffer || size == 0) return -1;
    buffer[0] = '\0';
    HWND hwnd = GetForegroundWindow();
    if (!hwnd) return -1;
    int len = GetWindowTextA(hwnd, buffer, (int)size - 1);
    if (len == 0) return -1;
    return 0;
}

/* ============================================================================
 * UI tree of the foreground window (pure Win32; no COM dependencies)
 *
 * Collects the foreground window plus its interactive child controls with
 * screen-space rectangles - what the LLM actually needs to target clicks.
 * ========================================================================== */

typedef struct uatree_ctx {
    rd_ui_element *elements;
    int count;
    int max;
    int max_depth;
} uatree_ctx;

/* Class-name -> friendly control type */
static const char *control_type_name(const char *class_name) {
    struct { const char *cls; const char *type; } map[] = {
        { "Button",          "Button" },
        { "Edit",            "Edit" },
        { "ComboBox",        "ComboBox" },
        { "ListBox",         "List" },
        { "Static",          "Text" },
        { "SysTreeView32",   "Tree" },
        { "SysListView32",   "List" },
        { "SysTabControl32", "Tab" },
        { "ToolbarWindow32", "ToolBar" },
        { "msctls_trackbar32", "Slider" },
        { "UpDown",          "Spinner" },
        { "Check",           "CheckBox" },
        { "RButton",         "RadioButton" },
    };
    for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); i++) {
        if (strcmp(class_name, map[i].cls) == 0) return map[i].type;
    }
    return "Other";
}

static void record_ui_element(uatree_ctx *ctx, HWND hwnd, int depth, int child_hint) {
    if (ctx->count >= ctx->max) return;
    if (!IsWindowVisible(hwnd)) return;

    char class_name[128] = {};
    GetClassNameA(hwnd, class_name, sizeof(class_name));

    char name[256] = {};
    GetWindowTextA(hwnd, name, sizeof(name));

    /* Unnamed deep controls are noise (only keep named ones past depth 1) */
    if (name[0] == 0 && depth > 1) return;

    RECT rc;
    GetClientRect(hwnd, &rc);
    POINT origin = {0, 0};
    ClientToScreen(hwnd, &origin);
    int w = rc.right - rc.left, h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return;

    LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);

    rd_ui_element *el = &ctx->elements[ctx->count++];
    memset(el, 0, sizeof(*el));
    static_assert(sizeof(el->name) == sizeof(name));
    static_assert(sizeof(el->class_name) == sizeof(class_name));
    static_assert(sizeof(el->automation_id) == sizeof(class_name));
    memcpy(el->name, name, sizeof(name));
    memcpy(el->class_name, class_name, sizeof(class_name));
    memcpy(el->automation_id, class_name, sizeof(class_name));
    snprintf(el->control_type, sizeof(el->control_type), "%s", control_type_name(class_name));
    el->x = origin.x;
    el->y = origin.y;
    el->width = w;
    el->height = h;
    el->is_enabled = ((style & WS_DISABLED) == 0) ? 1 : 0;
    el->is_visible = 1;
    el->child_count = child_hint;
}

typedef struct child_enum_ctx {
    uatree_ctx *ctx;
    int depth;
} child_enum_ctx;

typedef struct count_ctx { int n; } count_ctx;
static BOOL CALLBACK count_children_proc([[maybe_unused]] HWND h, LPARAM lparam) {
    ((count_ctx *)lparam)->n++;
    return TRUE;  /* full tree count; shallow hint is good enough */
}

static int count_child_tree(HWND hwnd) {
    count_ctx cc = {0};
    EnumChildWindows(hwnd, count_children_proc, (LPARAM)&cc);
    return cc.n;
}

static BOOL CALLBACK child_enum_proc(HWND hwnd, LPARAM lparam) {
    child_enum_ctx *cec = (child_enum_ctx *)lparam;

    int child_hint = count_child_tree(hwnd);

    record_ui_element(cec->ctx, hwnd, cec->depth, child_hint);

    if (cec->depth + 1 <= cec->ctx->max_depth && cec->ctx->count < cec->ctx->max) {
        child_enum_ctx sub = { .ctx = cec->ctx, .depth = cec->depth + 1 };
        EnumChildWindows(hwnd, child_enum_proc, (LPARAM)&sub);
    }
    return TRUE;
}

int rd_screen_analyze_get_ui_tree(rd_ui_element *elements, int max_elements,
                                  int max_depth) {
    if (!elements || max_elements <= 0) return 0;

    uatree_ctx ctx = { .elements = elements, .count = 0,
                       .max = max_elements, .max_depth = max_depth };

    HWND fg = GetForegroundWindow();
    if (!fg) return 0;

    /* The top-level window itself, then its children */
    record_ui_element(&ctx, fg, 0, 1);
    child_enum_ctx cec = { .ctx = &ctx, .depth = 1 };
    EnumChildWindows(fg, child_enum_proc, (LPARAM)&cec);
    return ctx.count;
}

/* ============================================================================
 * OCR (Tesseract 5 via C API) 
 * ========================================================================== */

int rd_screen_analyze_ocr_available(void) {
#ifdef HAVE_TESSERACT
    return 1; /* Tesseract linked */
#else
    return 0;
#endif
}

#ifdef HAVE_TESSERACT
/* Helper: run OCR on a Pix image */
static int ocr_run_on_pix(PIX *pix, const char *language, rd_ocr_result *result, int timeout_ms) {
    (void)timeout_ms; /* Not enforced here */
    TessBaseAPI *api = TessBaseAPICreate();
    if (!api) return -1;
    
    const char *datapath = getenv("TESSDATA_PREFIX");
    if (!datapath) datapath = "C:\\Program Files\\Tesseract-OCR\\tessdata";
    
    int ret = TessBaseAPIInit3(api, datapath, language ? language : "eng");
    if (ret != 0) {
        TessBaseAPIDelete(api);
        return -1;
    }
    
    TessBaseAPISetImage2(api, pix);
    TessBaseAPIRecognize(api, NULL);
    
    char *text = TessBaseAPIGetUTF8Text(api);
    if (!text) {
        TessBaseAPIDelete(api);
        return -1;
    }
    
    result->full_text = strdup(text);
    TessDeleteText(text);
    
    /* Get line-level bounding boxes via iterator */
    TessResultIterator *ri = TessBaseAPIGetIterator(api);
    TessPageIteratorLevel level = RIL_TEXTLINE;
    int line_count = 0;
    rd_ocr_line *lines = NULL;
    
    if (ri) {
        do {
            const char *line_text = TessResultIteratorGetUTF8Text(ri, level);
            if (line_text && *line_text) {
                int x1, y1, x2, y2;
                if (TessResultIteratorBoundingBox(ri, level, &x1, &y1, &x2, &y2)) {
                    lines = realloc(lines, (line_count + 1) * sizeof(rd_ocr_line));
                    lines[line_count].text = strdup(line_text);
                    lines[line_count].x = (float)x1;
                    lines[line_count].y = (float)y1;
                    lines[line_count].w = (float)(x2 - x1);
                    lines[line_count].h = (float)(y2 - y1);
                    line_count++;
                }
            }
            TessDeleteText(line_text);
        } while (TessResultIteratorNext(ri, level));
        TessResultIteratorDelete(ri);
    }
    
    result->lines = lines;
    result->line_count = line_count;
    
    TessBaseAPIDelete(api);
    return 0;
}

int rd_screen_analyze_ocr(const rd_analyze_region *region, const char *language,
                          rd_ocr_result *result, int timeout_ms) {
    if (!result) return -1;
    memset(result, 0, sizeof(*result));

    /* Capture the screen region */
    int width = 1920, height = 1080;
    if (region) {
        width = region->width > 0 ? region->width : width;
        height = region->height > 0 ? region->height : height;
    }
    
    /* For now, capture full screen via GDI (same as DXGI fallback) */
    HDC hdcScreen = GetDC(NULL);
    HDC hdcMem = CreateCompatibleDC(hdcScreen);
    HBITMAP hBitmap = CreateCompatibleBitmap(hdcScreen, width, height);
    HBITMAP hOld = SelectObject(hdcMem, hBitmap);
    
    int srcX = region ? region->x : 0;
    int srcY = region ? region->y : 0;
    BitBlt(hdcMem, 0, 0, width, height, hdcScreen, srcX, srcY, SRCCOPY);
    
    /* Convert to 32bpp DIB for Leptonica */
    BITMAPINFOHEADER bi = {0};
    bi.biSize = sizeof(bi);
    bi.biWidth = width;
    bi.biHeight = -height;  /* top-down */
    bi.biPlanes = 1;
    bi.biBitCount = 32;
    bi.biCompression = BI_RGB;
    
    size_t rowBytes = ((width * 32 + 31) / 32) * 4;
    uint8_t *pixels = malloc(rowBytes * height);
    GetDIBits(hdcMem, hBitmap, 0, height, pixels, (BITMAPINFO *)&bi, DIB_RGB_COLORS);
    
    SelectObject(hdcMem, hOld);
    DeleteObject(hBitmap);
    DeleteDC(hdcMem);
    ReleaseDC(NULL, hdcScreen);
    
    /* Create Leptonica Pix from BGRA buffer (Tesseract wants RGB) */
    PIX *pix = pixCreate(width, height, 32);
    uint32_t *dst = (uint32_t *)pixGetData(pix);
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            uint8_t b = pixels[(y * rowBytes) + x * 4 + 0];
            uint8_t g = pixels[(y * rowBytes) + x * 4 + 1];
            uint8_t r = pixels[(y * rowBytes) + x * 4 + 2];
            dst[y * width + x] = (r << 16) | (g << 8) | b | 0xFF000000;
        }
    }
    free(pixels);
    
    int ret = ocr_run_on_pix(pix, language, result, timeout_ms);
    pixDestroy(&pix);
    return ret;
}

int rd_screen_analyze_ocr_buffer(const uint8_t *bgra, int width, int height,
                                 const char *language, rd_ocr_result *result,
                                 int timeout_ms) {
    (void)language; (void)timeout_ms;
    if (!result || !bgra) return -1;
    memset(result, 0, sizeof(*result));
    
    /* Create Leptonica Pix from BGRA buffer */
    PIX *pix = pixCreate(width, height, 32);
    uint32_t *dst = (uint32_t *)pixGetData(pix);
    size_t rowBytes = ((width * 32 + 31) / 32) * 4;
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            uint8_t b = bgra[(y * rowBytes) + x * 4 + 0];
            uint8_t g = bgra[(y * rowBytes) + x * 4 + 1];
            uint8_t r = bgra[(y * rowBytes) + x * 4 + 2];
            dst[y * width + x] = (r << 16) | (g << 8) | b | 0xFF000000;
        }
    }
    
    int ret = ocr_run_on_pix(pix, language, result, timeout_ms);
    pixDestroy(&pix);
    return ret;
}
#else /* !HAVE_TESSERACT */

int rd_screen_analyze_ocr(const rd_analyze_region *region, const char *language,
                          rd_ocr_result *result, int timeout_ms) {
    (void)region; (void)language; (void)timeout_ms;
    if (!result) return -1;
    memset(result, 0, sizeof(*result));
    
    int width = 1920, height = 1080;
    if (region) {
        width = region->width > 0 ? region->width : width;
        height = region->height > 0 ? region->height : height;
    }
    const char *mock = "OCR unavailable (Tesseract not linked)";
    result->full_text = strdup(mock);
    result->lines = calloc(1, sizeof(rd_ocr_line));
    result->lines[0].text = strdup(mock);
    result->lines[0].x = result->lines[0].y = 0;
    result->lines[0].w = (float)width;
    result->lines[0].h = (float)height;
    result->line_count = 1;
    return 0;
}

int rd_screen_analyze_ocr_buffer(const uint8_t *bgra, int width, int height,
                                 const char *language, rd_ocr_result *result,
                                 int timeout_ms) {
    (void)bgra; (void)width; (void)height;
    return rd_screen_analyze_ocr(nullptr, language, result, timeout_ms);
}
#endif

void rd_screen_analyze_ocr_result_free(rd_ocr_result *result) {
    if (!result) return;
    if (result->lines) {
        for (int i = 0; i < result->line_count; i++) {
            free(result->lines[i].text);
        }
        free(result->lines);
    }
    free(result->full_text);
    memset(result, 0, sizeof(*result));
}

/* ============================================================================
 * Summary assembly (JSON blobs for LLM context)
 * ========================================================================== */

static char *xstrdup(const char *s) {
    if (!s) s = "";
    size_t n = strlen(s);
    char *out = (char *)malloc(n + 1);
    if (out) memcpy(out, s, n + 1);
    return out;
}

static void json_escape_into(char *dst, size_t dst_cap, const char *src) {
    size_t o = 0;
    for (; *src && o + 2 < dst_cap; src++) {
        switch (*src) {
        case '"': dst[o++] = '\\'; dst[o++] = '"'; break;
        case '\\': dst[o++] = '\\'; dst[o++] = '\\'; break;
        case '\n': dst[o++] = '\\'; dst[o++] = 'n'; break;
        case '\r': dst[o++] = '\\'; dst[o++] = 'r'; break;
        case '\t': dst[o++] = '\\'; dst[o++] = 't'; break;
        default: dst[o++] = *src; break;
        }
    }
    dst[o] = '\0';
}

int rd_screen_analyze_summary(const rd_analyze_region *region, rd_screen_summary *summary) {
    if (!summary) return -1;
    memset(summary, 0, sizeof(*summary));

    /* Active window title */
    char title[256] = "";
    rd_screen_analyze_get_active_title(title, sizeof(title));
    summary->active_title = xstrdup(title);

    /* OCR text */
    rd_ocr_result ocr;
    memset(&ocr, 0, sizeof(ocr));
    if (rd_screen_analyze_ocr(region, NULL, &ocr, 3000) == 0) {
        summary->ocr_text = ocr.full_text;
        ocr.full_text = NULL;
    }
    rd_screen_analyze_ocr_result_free(&ocr);

    /* UI elements -> JSON */
    rd_ui_element els[32];
    int el_count = rd_screen_analyze_get_ui_tree(els, 32, 3);
    if (el_count > 0) {
        char *buf = (char *)malloc(el_count * 512 + 16);
        if (buf) {
            char *p = buf;
            size_t cap = (size_t)el_count * 512 + 16;
            p += sprintf(p, "[");
            for (int i = 0; i < el_count && (size_t)(p - buf) + 256 < cap; i++) {
                char name_e[512] = "";
                json_escape_into(name_e, sizeof(name_e), els[i].name);
                char cls_e[256] = "";
                json_escape_into(cls_e, sizeof(cls_e), els[i].class_name);
                p += sprintf(p, "%s{\"name\":\"%s\",\"class\":\"%s\",\"type\":\"%s\",\"rect\":[%d,%d,%d,%d],\"enabled\":%s,\"visible\":%s,\"children\":%d}"
                             , i ? "," : "",
                             name_e, cls_e, els[i].control_type,
                             els[i].x, els[i].y, els[i].width, els[i].height,
                             els[i].is_enabled ? "true" : "false",
                             els[i].is_visible ? "true" : "false",
                             els[i].child_count);
            }
            p += sprintf(p, "]");
            summary->ui_elements_json = buf;
        }
    }

    /* Windows -> JSON */
    rd_window_info wins[16];
    int w_count = rd_screen_analyze_get_windows(wins, 16);
    if (w_count > 0) {
        char *buf = (char *)malloc(w_count * 512 + 16);
        if (buf) {
            char *p = buf;
            size_t cap = (size_t)w_count * 512 + 16;
            p += sprintf(p, "[");
            for (int i = 0; i < w_count && (size_t)(p - buf) + 256 < cap; i++) {
                char title_e[512] = "";
                json_escape_into(title_e, sizeof(title_e), wins[i].title);
                p += sprintf(p, "%s{\"title\":\"%s\",\"pid\":%u,\"rect\":[%d,%d,%d,%d],\"foreground\":%s}"
                             , i ? "," : "",
                             title_e, wins[i].pid,
                             wins[i].x, wins[i].y, wins[i].width, wins[i].height,
                             wins[i].is_foreground ? "true" : "false");
            }
            p += sprintf(p, "]");
            summary->windows_json = buf;
        }
    }

    /* Timestamp */
    LARGE_INTEGER freq, now;
    if (QueryPerformanceFrequency(&freq) && QueryPerformanceCounter(&now) &&
        freq.QuadPart > 0) {
        summary->timestamp_us = (uint64_t)((now.QuadPart * 1000000LL) / freq.QuadPart);
    }

    return 0;
}

void rd_screen_analyze_summary_free(rd_screen_summary *summary) {
    if (!summary) return;
    free(summary->active_title);
    free(summary->ocr_text);
    free(summary->ui_elements_json);
    free(summary->windows_json);
    memset(summary, 0, sizeof(*summary));
}
