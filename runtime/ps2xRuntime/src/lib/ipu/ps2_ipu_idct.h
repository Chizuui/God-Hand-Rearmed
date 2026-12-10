/* The IPU's inverse DCT (ps2_ipu.c's BDEC / IDEC / VDEC blocks): the Chen-Wang fast integer IDCT of the MPEG Software
 * Simulation Group's mpeg2decode (idct.c, free to use), in place of the double-precision formula the decoder had: a
 * fraction of the work (the formula was a quarter of the video decoder's time on a phone; the Redmi 13C, Dec 10). Held
 * to IEEE 1180's accuracy against that formula by tests/unit (testIpuIdct). Natural coefficient order. */
#ifndef PS2X_IPU_IDCT_H
#define PS2X_IPU_IDCT_H

#include <stdint.h>
#include <string.h>

enum { PS2X_IDCT_W1 = 2841, PS2X_IDCT_W2 = 2676, PS2X_IDCT_W3 = 2408, /* 2048 * sqrt(2) * cos(k * pi / 16) */
       PS2X_IDCT_W5 = 1609, PS2X_IDCT_W6 = 1108, PS2X_IDCT_W7 = 565 };

static inline void ps2x_idct_row(int16_t *b)
{
    int x0, x1, x2, x3, x4, x5, x6, x7, x8;
    if (!((x1 = b[4] * 2048) | (x2 = b[6]) | (x3 = b[2]) | (x4 = b[1]) | (x5 = b[7]) | (x6 = b[5]) | (x7 = b[3])))
    {
        const int16_t dc = (int16_t)(b[0] * 8);
        b[0] = b[1] = b[2] = b[3] = b[4] = b[5] = b[6] = b[7] = dc;
        return;
    }
    x0 = b[0] * 2048 + 128;
    x8 = PS2X_IDCT_W7 * (x4 + x5);
    x4 = x8 + (PS2X_IDCT_W1 - PS2X_IDCT_W7) * x4;
    x5 = x8 - (PS2X_IDCT_W1 + PS2X_IDCT_W7) * x5;
    x8 = PS2X_IDCT_W3 * (x6 + x7);
    x6 = x8 - (PS2X_IDCT_W3 - PS2X_IDCT_W5) * x6;
    x7 = x8 - (PS2X_IDCT_W3 + PS2X_IDCT_W5) * x7;
    x8 = x0 + x1;
    x0 -= x1;
    x1 = PS2X_IDCT_W6 * (x3 + x2);
    x2 = x1 - (PS2X_IDCT_W2 + PS2X_IDCT_W6) * x2;
    x3 = x1 + (PS2X_IDCT_W2 - PS2X_IDCT_W6) * x3;
    x1 = x4 + x6;
    x4 -= x6;
    x6 = x5 + x7;
    x5 -= x7;
    x7 = x8 + x3;
    x8 -= x3;
    x3 = x0 + x2;
    x0 -= x2;
    x2 = (181 * (x4 + x5) + 128) >> 8;
    x4 = (181 * (x4 - x5) + 128) >> 8;
    b[0] = (int16_t)((x7 + x1) >> 8);
    b[1] = (int16_t)((x3 + x2) >> 8);
    b[2] = (int16_t)((x0 + x4) >> 8);
    b[3] = (int16_t)((x8 + x6) >> 8);
    b[4] = (int16_t)((x8 - x6) >> 8);
    b[5] = (int16_t)((x0 - x4) >> 8);
    b[6] = (int16_t)((x3 - x2) >> 8);
    b[7] = (int16_t)((x7 - x1) >> 8);
}

static inline int16_t ps2x_idct_clamp(int v, int lo, int hi) { return (int16_t)(v < lo ? lo : v > hi ? hi : v); }

/* One column (stride 8), into `out` clamped to [lo, hi]. */
static inline void ps2x_idct_col(const int16_t *b, int16_t *out, int lo, int hi)
{
    int x0, x1, x2, x3, x4, x5, x6, x7, x8;
    if (!((x1 = b[8 * 4] * 256) | (x2 = b[8 * 6]) | (x3 = b[8 * 2]) | (x4 = b[8 * 1]) | (x5 = b[8 * 7]) |
          (x6 = b[8 * 5]) | (x7 = b[8 * 3])))
    {
        const int16_t dc = ps2x_idct_clamp((b[0] + 32) >> 6, lo, hi);
        out[8 * 0] = out[8 * 1] = out[8 * 2] = out[8 * 3] = out[8 * 4] = out[8 * 5] = out[8 * 6] = out[8 * 7] = dc;
        return;
    }
    x0 = b[0] * 256 + 8192;
    x8 = PS2X_IDCT_W7 * (x4 + x5) + 4;
    x4 = (x8 + (PS2X_IDCT_W1 - PS2X_IDCT_W7) * x4) >> 3;
    x5 = (x8 - (PS2X_IDCT_W1 + PS2X_IDCT_W7) * x5) >> 3;
    x8 = PS2X_IDCT_W3 * (x6 + x7) + 4;
    x6 = (x8 - (PS2X_IDCT_W3 - PS2X_IDCT_W5) * x6) >> 3;
    x7 = (x8 - (PS2X_IDCT_W3 + PS2X_IDCT_W5) * x7) >> 3;
    x8 = x0 + x1;
    x0 -= x1;
    x1 = PS2X_IDCT_W6 * (x3 + x2) + 4;
    x2 = (x1 - (PS2X_IDCT_W2 + PS2X_IDCT_W6) * x2) >> 3;
    x3 = (x1 + (PS2X_IDCT_W2 - PS2X_IDCT_W6) * x3) >> 3;
    x1 = x4 + x6;
    x4 -= x6;
    x6 = x5 + x7;
    x5 -= x7;
    x7 = x8 + x3;
    x8 -= x3;
    x3 = x0 + x2;
    x0 -= x2;
    x2 = (181 * (x4 + x5) + 128) >> 8;
    x4 = (181 * (x4 - x5) + 128) >> 8;
    out[8 * 0] = ps2x_idct_clamp((x7 + x1) >> 14, lo, hi);
    out[8 * 1] = ps2x_idct_clamp((x3 + x2) >> 14, lo, hi);
    out[8 * 2] = ps2x_idct_clamp((x0 + x4) >> 14, lo, hi);
    out[8 * 3] = ps2x_idct_clamp((x8 + x6) >> 14, lo, hi);
    out[8 * 4] = ps2x_idct_clamp((x8 - x6) >> 14, lo, hi);
    out[8 * 5] = ps2x_idct_clamp((x0 - x4) >> 14, lo, hi);
    out[8 * 6] = ps2x_idct_clamp((x3 - x2) >> 14, lo, hi);
    out[8 * 7] = ps2x_idct_clamp((x7 - x1) >> 14, lo, hi);
}

/* in: 64 coefficients, row-major (row v holds the horizontal frequencies), in [-2048, 2047]; out: the pixels, clamped
 * to [lo, hi] (lo >= -256, hi <= 255). in and out may not overlap. */
static inline void ps2x_idct_8x8(const int16_t *in, int16_t *out, int lo, int hi)
{
    int16_t b[64];
    int i;
    memcpy(b, in, sizeof b);
    for (i = 0; i < 8; i++)
        ps2x_idct_row(b + 8 * i);
    for (i = 0; i < 8; i++)
        ps2x_idct_col(b + i, out + i, lo, hi);
}

#endif
