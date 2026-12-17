#ifndef __DITHERING_H__
#define __DITHERING_H__

#include "image.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Bayer matrix for ordered dithering (4x4) */
extern uint8 bayerMatrix[16];

/* Parse -d, -dither, -d1..-d9: strength, 0 if not a dither flag, -1 if malformed */
int dither_parse_flag(const char * arg);

/* Ordered-dither offset for pixel (x, y): the Bayer value centred on zero,
   (2m - 15) / 2 = -7.5 .. +7.5 steps, so it adds no brightness bias. */
static inline int dither_offset(uint32 x, uint32 y, int strength) {
    int m = bayerMatrix[((y & 3) << 2) + (x & 3)];
    return ((2 * m - 15) * strength) / 2;
}

/* Fast color clamping to 0-255 range */
static inline uint8 clamp(int n) {
    n &= -(n >= 0);
    return n | ((255 - n) >> 31);
}

#ifdef __cplusplus
}
#endif

#endif /* __DITHERING_H__ */
