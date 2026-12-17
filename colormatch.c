/*
 * colormatch - Fast color matching using k-d tree
 * 
 * This tool maps pixels in a 24-bit RGB image to the nearest colors
 * in a provided palette using k-d tree for fast lookups.
 * 
 * Usage: colormatch <input.bmp> <palette.bmp> <output.bmp> [-d[1-9]]
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "image.h"
#include "bitmap.h"
#include "dithering.h"
#include "kdtree.h"
#include "term.h"

/* Extract palette from an indexed bitmap */
bool extract_palette(bitmap bmp, rgb_t *palette, uint32 *num_colors) {
    if (!bmp || !bmp->pal) return false;
    
    /* Determine palette size based on format */
    uint32 pal_size = 0;
    switch (bmp->format) {
        case BMF_BINARY:   pal_size = 2; break;
        case BMF_INDEXED2: pal_size = 4; break;
        case BMF_INDEXED4: pal_size = 16; break;
        case BMF_INDEXED8: pal_size = 256; break;
        default: return false;
    }

    /* Keep every entry in its original slot (black included), so output
       indices match the source palette. bmp_load() already gives RGB. */
    memcpy(palette, bmp->pal, pal_size * sizeof(rgb_t));

    /* Drop the black padding a short (clrUsed) palette leaves at the end,
       keeping one black entry if the palette has no other */
    uint32 n = pal_size;
    while (n > 1 && !palette[n - 1].r && !palette[n - 1].g && !palette[n - 1].b) n--;
    if (n < pal_size) {
        bool has_black = false;
        for (uint32 i = 0; i < n; i++)
            if (!palette[i].r && !palette[i].g && !palette[i].b) has_black = true;
        if (!has_black) n++;
    }
    *num_colors = n;
    return true;
}

/* Map image to palette using k-d tree */
bitmap map_to_palette(bitmap src, rgb_t *palette, uint32 num_colors, int ditherStrength) {
    if (!src || !palette || num_colors == 0) return NULL;
    if (src->format != BMF_RGB24) return NULL;

    kdtree_t *kdtree = kdtree_create(palette, num_colors);
    if (!kdtree) return NULL;

    /* Create output indexed bitmap - always use 8-bit format */
    bitmap dst = bitmap_create(src->width, src->height, BMF_INDEXED8, true);
    if (!dst) {
        kdtree_destroy(kdtree);
        return NULL;
    }
    memcpy(dst->pal, palette, num_colors * sizeof(rgb_t));

    /* Map pixels to their nearest palette color */
    uint8 *data = src->data;
    uint32 idx = 0;
    for (uint32 y = 0; y < src->height; y++) {
        for (uint32 x = 0; x < src->width; x++, idx++) {
            int t = ditherStrength ? dither_offset(x, y, ditherStrength) : 0;
            dst->data[idx] = kdtree_nearest(kdtree, clamp(data[idx * 3 + 0] + t),
                                                    clamp(data[idx * 3 + 1] + t),
                                                    clamp(data[idx * 3 + 2] + t));
        }
        term_progress("Mapping", y + 1, src->height);
    }

    kdtree_destroy(kdtree);
    return dst;
}

static void usage(void) {
    term_usage("colormatch", "input.bmp palette.bmp output.bmp [-d[1-9]]");
    term_option("input.bmp",   "24-bit Windows bitmap to remap");
    term_option("palette.bmp", "1, 4 or 8-bit indexed bitmap giving the palette");
    term_option("output.bmp",  "8-bit indexed result");
    term_option("-d, -dither", "ordered dithering, strength 2");
    term_option("-d1 .. -d9",  "ordered dithering with the given strength");
    putchar('\n');
}

int main(int argc, char *argv[]) {
    const char *input_file = NULL, *palette_file = NULL, *output_file = NULL;
    int ditherStrength = 0;
    clock_t start = clock();

    term_init();
    term_banner("COLORMATCH", "k-d tree nearest-color palette mapping");

    /* arguments: three file names in order, dither flag anywhere */
    for (int i = 1; i < argc; i++) {
        int d = dither_parse_flag(argv[i]);
        if (d > 0)
            ditherStrength = d;
        else if (d < 0 || argv[i][0] == '-')
            term_warn("unknown option '%s' ignored", argv[i]);
        else if (!input_file)
            input_file = argv[i];
        else if (!palette_file)
            palette_file = argv[i];
        else if (!output_file)
            output_file = argv[i];
        else
            term_warn("extra argument '%s' ignored", argv[i]);
    }

    if (!output_file) {
        usage();
        return 1;
    }

    term_field("Input", "%s", input_file);
    term_field("Palette", "%s", palette_file);
    term_field("Output", "%s", output_file);
    if (ditherStrength)
        term_field("Dither", "on, strength %d", ditherStrength);
    else
        term_field("Dither", "off");
    putchar('\n');

    /* Load input image */
    term_step("Loading %s", input_file);
    bitmap src = bmp_load(input_file);
    if (!src) {
        term_error("cannot load '%s' or it is not a valid BMP", input_file);
        return 1;
    }
    if (src->format != BMF_RGB24) {
        term_error("input bitmap must be 24-bit (this one is %d-bit)", src->format);
        bitmap_destroy(&src);
        return 1;
    }
    term_ok("%u x %u pixels, 24-bit", src->width, src->height);

    /* Load palette image */
    term_step("Loading palette %s", palette_file);
    bitmap pal_bmp = bmp_load(palette_file);
    if (!pal_bmp) {
        term_error("cannot load '%s' or it is not a valid BMP", palette_file);
        bitmap_destroy(&src);
        return 1;
    }

    /* Extract palette */
    rgb_t palette[256];
    uint32 num_colors = 0;
    if (!extract_palette(pal_bmp, palette, &num_colors)) {
        term_error("'%s' has no palette (it must be a 1, 4 or 8-bit image)", palette_file);
        bitmap_destroy(&src);
        bitmap_destroy(&pal_bmp);
        return 1;
    }
    bitmap_destroy(&pal_bmp);
    term_ok("%u palette entries", num_colors);

    /* Map to palette */
    bitmap dst = map_to_palette(src, palette, num_colors, ditherStrength);
    if (!dst) {
        term_error("not enough memory to map the image");
        bitmap_destroy(&src);
        return 1;
    }

    /* Save result */
    term_step("Saving %s", output_file);
    if (!bmp_save(output_file, &dst)) {
        term_error("cannot write '%s'", output_file);
        bitmap_destroy(&src);
        bitmap_destroy(&dst);
        return 1;
    }
    term_done(start);
    putchar('\n');

    bitmap_destroy(&src);
    bitmap_destroy(&dst);
    return 0;
}
