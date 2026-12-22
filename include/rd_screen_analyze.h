#ifndef RD_SCREEN_ANALYZE_H
#define RD_SCREEN_ANALYZE_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Window info */
typedef struct rd_window_info {
    uint32_t pid;
    uint32_t hwnd_value;     /* hwnd as integer for JSON */
    char title[256];
    char class_name[128];
    int x, y, width, height;
    int is_visible;
    int is_foreground;
} rd_window_info;

/* Process info */
typedef struct rd_process_info {
    uint32_t pid;
    char name[128];
    uint32_t handle_count;
    uint64_t working_set_kb;
} rd_process_info;

/* UI element (from UI Automation) */
typedef struct rd_ui_element {
    char name[256];
    char class_name[128];
    char control_type[64];
    int x, y, width, height;
    char automation_id[128];
    int is_enabled;
    int is_visible;
    int child_count;
} rd_ui_element;

/* OCR result */
typedef struct rd_ocr_line {
    char *text;
    float x, y, w, h;        /* Bounding rectangle in pixels */
} rd_ocr_line;

typedef struct rd_ocr_result {
    rd_ocr_line *lines;
    int line_count;
    char *full_text;          /* All lines joined with \n */
} rd_ocr_result;

/* Region to analyze (NULL = whole screen) */
typedef struct rd_analyze_region {
    int x, y, width, height;
} rd_analyze_region;

/* ---- Enumerate windows ---- */
int rd_screen_analyze_get_windows(rd_window_info *windows, int max_count);

/* ---- Enumerate processes ---- */
int rd_screen_analyze_get_processes(rd_process_info *processes, int max_count);

/* ---- Get foreground window title ---- */
int rd_screen_analyze_get_active_title(char *buffer, size_t size);

/* ---- UI Automation tree walk ---- */
int rd_screen_analyze_get_ui_tree(rd_ui_element *elements, int max_elements, int max_depth);

/* ---- OCR (Windows.Media.Ocr, Win10+) ---- */

/* Check if OCR is available on this system */
int rd_screen_analyze_ocr_available(void);

/* Run OCR on a screen region (captures screen internally).
   language: BCP-47 tag (e.g. "en-US", "zh-Hans"), or NULL for system default. */
int rd_screen_analyze_ocr(const rd_analyze_region *region, const char *language,
                          rd_ocr_result *result, int timeout_ms);

/* Run OCR on raw BGRA32 pixels (e.g. a captured frame buffer) */
int rd_screen_analyze_ocr_buffer(const uint8_t *bgra, int width, int height,
                                 const char *language, rd_ocr_result *result, int timeout_ms);

/* Free OCR result */
void rd_screen_analyze_ocr_result_free(rd_ocr_result *result);

/* ---- Combined screen analysis ---- */
typedef struct rd_screen_summary {
    char *active_title;
    char *ocr_text;
    char *ui_elements_json;
    char *windows_json;
    uint64_t timestamp_us;
} rd_screen_summary;

/* Build a full screen summary for LLM context (JSON blobs allocated with malloc) */
int rd_screen_analyze_summary(const rd_analyze_region *region, rd_screen_summary *summary);

/* Free summary */
void rd_screen_analyze_summary_free(rd_screen_summary *summary);

#ifdef __cplusplus
}
#endif

#endif