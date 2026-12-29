#ifndef RD_SIZE_H
#define RD_SIZE_H

#include <stddef.h>
#include <stdint.h>
#if __has_include(<stdckdint.h>)
#include <stdckdint.h>
#endif

/* SDKs can ship the C23 compiler before the checked arithmetic header.
 * In either case leave the caller's size unchanged on overflow. */
[[nodiscard]] static inline bool rd_size_add(size_t a, size_t b, size_t *out) {
    size_t result;
#ifdef __STDC_VERSION_STDCKDINT_H__
    if (ckd_add(&result, a, b)) return false;
#else
    if (a > SIZE_MAX - b) return false;
    result = a + b;
#endif
    *out = result;
    return true;
}

[[nodiscard]] static inline bool rd_size_mul(size_t a, size_t b, size_t *out) {
    size_t result;
#ifdef __STDC_VERSION_STDCKDINT_H__
    if (ckd_mul(&result, a, b)) return false;
#else
    if (b && a > SIZE_MAX / b) return false;
    result = a * b;
#endif
    *out = result;
    return true;
}

/* Source capture and the wire decoder share this upper bound. Individual
 * codecs may impose smaller dimensions, even for compressed payloads. */
#define RD_FRAME_DIM_LIMIT 16384
[[nodiscard]] static inline bool rd_bgra_size(int width, int height, size_t *bytes) {
    if (width <= 0 || height <= 0 ||
        width > RD_FRAME_DIM_LIMIT || height > RD_FRAME_DIM_LIMIT) return false;
    return rd_size_mul((size_t)width * 4, (size_t)height, bytes);
}

#endif
