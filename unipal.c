/* UNIPAL.C: reduce an RGB 24-bit image to 8-bit using uniform palette */
/* Coded by Trinh D.D. Nguyen, Dec 2024 */

#include <stdio.h>
#include <string.h>
#include <time.h>
#include "image.h"
#include "bitmap.h"
#include "dithering.h"
#include "term.h"

typedef struct cube_t {
    uint32  r, g, b;
    uint32  count;
} cube, cubes[256];

/* fast RGB quantization using uniform palette; *used receives the number
   of palette entries that ended up holding pixels */
bitmap quantize_uniform(const bitmap bmp, int ditherStrength, uint32 * used) {
    if (!bmp) return NULL;
    if (bmp->format != BMF_RGB24) return NULL;

    /* create output indexed bitmap */
    bitmap res = bitmap_create(bmp->width, bmp->height, BMF_INDEXED8, true);
    if (!res) return NULL;

    cubes uniCubes = {0};       /* RGB cubes */
    uint8 * src = bmp->data;    /* pointer to source bitmap bits */
    uint8 * dst = res->data;    /* pointer to output bitmap bits */

    /* quantize and accumulate colors for palette generation */
    for (uint32 y = 0; y < bmp->height; y++) {
        for (uint32 x = 0; x < bmp->width; x++) {
            int t = ditherStrength ? dither_offset(x, y, ditherStrength) : 0;
            int r = clamp((*src++) + t);
            int g = clamp((*src++) + t);
            int b = clamp((*src++) + t);
            /* quantize */
            uint8 k = ((r >> 5) << 5) + ((g >> 5) << 2) + (b >> 6);
            (*dst++) = k;

            /* preparing RGB cubes for CLUT */
            uniCubes[k].r += r;
            uniCubes[k].g += g;
            uniCubes[k].b += b;
            uniCubes[k].count++;
        }
        term_progress("Quantizing", y + 1, bmp->height);
    }

    /* generate a uniform CLUT based on the quantized colors */
    *used = 0;
    for (int i = 0; i < 256; i++)
        if (uniCubes[i].count) {
            res->pal[i].r = (uniCubes[i].r / uniCubes[i].count);
            res->pal[i].g = (uniCubes[i].g / uniCubes[i].count);
            res->pal[i].b = (uniCubes[i].b / uniCubes[i].count);
            (*used)++;
        }

    return res;
}

static void usage(void) {
    term_usage("unipal", "input.bmp [output.bmp] [-d[1-9]]");
    term_option("input.bmp",  "24-bit Windows bitmap to reduce");
    term_option("output.bmp", "8-bit result (default: output.bmp)");
    term_option("-d, -dither", "ordered dithering, strength 2");
    term_option("-d1 .. -d9", "ordered dithering with the given strength");
    putchar('\n');
}

/* main program */
int main(int argc, char * argv[]) {
    bitmap  bmp;
    int     ditherStrength = 0;  /* 0=off, 1-9=strength levels */
    const char * input = NULL, * output = "output.bmp";
    bool    haveOutput = false;
    clock_t start = clock();

    term_init();
    term_banner("UNIPAL", "uniform palette color reduction (3:3:2)");

    /* arguments: two file names and a dither flag, in any order */
    for (int i = 1; i < argc; i++) {
        int d = dither_parse_flag(argv[i]);
        if (d > 0)
            ditherStrength = d;
        else if (d < 0 || argv[i][0] == '-')
            term_warn("unknown option '%s' ignored", argv[i]);
        else if (!input)
            input = argv[i];
        else if (!haveOutput) {
            output = argv[i];
            haveOutput = true;
        }
        else
            term_warn("extra argument '%s' ignored", argv[i]);
    }

    if (!input) {
        usage();
        return 1;
    }

    term_field("Input", "%s", input);
    term_field("Output", "%s", output);
    if (ditherStrength)
        term_field("Dither", "on, strength %d", ditherStrength);
    else
        term_field("Dither", "off");
    putchar('\n');

    /* Validate input file extension */
    size_t len = strlen(input);
    if (len < 4 || (strcmp(input + len - 4, ".bmp") != 0 && strcmp(input + len - 4, ".BMP") != 0)) {
        term_error("input file must be a BMP file (.bmp extension)");
        return 1;
    }

    term_step("Loading %s", input);
    if (!(bmp = bmp_load(input))) {
        term_error("cannot load '%s' or it is not a valid BMP", input);
        return 1;
    }

    if (bmp->format != BMF_RGB24) {
        term_error("input bitmap must be 24-bit (this one is %d-bit)", bmp->format);
        bitmap_destroy(&bmp);
        return 1;
    }
    term_ok("%u x %u pixels, 24-bit", bmp->width, bmp->height);

    uint32 used = 0;
    bitmap res = quantize_uniform(bmp, ditherStrength, &used);
    int status = 0;

    if (res) {
        term_ok("%u of 256 palette entries used", used);
        term_step("Saving %s", output);
        if (!bmp_save(output, &res)) {
            term_error("cannot write '%s'", output);
            status = 1;
        }
        else
            term_done(start);
        bitmap_destroy(&res);
    }
    else {
        term_error("not enough memory for the output bitmap");
        status = 1;
    }

    putchar('\n');
    bitmap_destroy(&bmp);
    return status;
}
