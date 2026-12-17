#include <string.h>
#include "dithering.h"

/* Bayer matrix for ordered dithering (4x4) */
uint8 bayerMatrix[16] = { 
    0,  8,  2, 10, 
   12,  4, 14,  6,
    3, 11,  1,  9,
   15,  7, 13,  5
};

/* -d, -dither, -d1..-d9 (also -D...): strength 1-9, 0 if the argument is
   not a dither flag, -1 if it looks like one but is malformed */
int dither_parse_flag(const char * arg) {
    if (arg[0] != '-' || (arg[1] != 'd' && arg[1] != 'D')) return 0;
    if (arg[2] >= '1' && arg[2] <= '9' && arg[3] == '\0') return arg[2] - '0';
    if (!strcmp(arg + 1, "d") || !strcmp(arg + 1, "D") || !strcmp(arg + 1, "dither"))
        return 2;   /* default strength */
    return -1;
}
