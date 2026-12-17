/*
 * Octree Color Quantization
 * 
 * This program reduces the number of colors in a 24-bit RGB image using
 * the octree color quantization algorithm. The algorithm builds an octree
 * structure to represent the color space and then prunes it to reduce
 * the palette to a specified number of colors.
 * 
 * Usage: octree <input.bmp> <output.bmp> [colors] [-d[1-9]]
 *        colors: number of colors in output palette (default: 256, max: 256)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "image.h"
#include "bitmap.h"
#include "dithering.h"
#include "term.h"

#define MAX_DEPTH 8
#define MAX_COLORS 256
#define BUILD_LEAF_CAP 65536    /* fold the deepest level while building past this */

/* Octree node structure */
typedef struct octree_node {
    struct octree_node *children[8];   /* 8 children for each octant */
    struct octree_node *next;          /* for reducible list */
    uint8 is_leaf;                      /* 1 if this is a leaf node */
    uint8 in_palette;                   /* 1 once given a palette slot */
    uint8 palette_index;                /* index in the color palette */
    uint32 pixel_count;                 /* pixels in this node's subtree */
    uint64 red_sum;                     /* sum of red values (leaves) */
    uint64 green_sum;                   /* sum of green values (leaves) */
    uint64 blue_sum;                    /* sum of blue values (leaves) */
} octree_node_t;

/* Octree structure */
typedef struct {
    octree_node_t *root;
    uint32 leaf_count;
    uint32 max_colors;
    uint32 leaf_depth;                  /* new nodes at this depth become leaves */
    octree_node_t *reducible_nodes[MAX_DEPTH];  /* list of reducible nodes at each level */
} octree_t;

/* Function prototypes */
octree_t *octree_create(uint32 max_colors);
void octree_destroy(octree_t *tree);
octree_node_t *octree_node_create(void);
void octree_node_destroy(octree_node_t *node);
void octree_add_color(octree_t *tree, uint8 r, uint8 g, uint8 b);
void octree_reduce(octree_t *tree, uint32 max_colors);
void octree_build_palette(octree_t *tree, rgb_t *palette, uint32 *num_colors);
void octree_get_palette_index(octree_node_t *node, uint8 r, uint8 g, uint8 b, uint32 depth, uint8 *index);
bitmap quantize_image(bitmap src, uint32 max_colors, int ditherStrength,
                      uint32 *initial, uint32 *final);

/* Create a new octree */
octree_t *octree_create(uint32 max_colors) {
    octree_t *tree = (octree_t *)malloc(sizeof(octree_t));
    if (!tree) return NULL;

    tree->root = NULL;
    tree->leaf_count = 0;
    tree->max_colors = (max_colors > MAX_COLORS) ? MAX_COLORS : max_colors;
    tree->leaf_depth = MAX_DEPTH;

    for (int i = 0; i < MAX_DEPTH; i++) {
        tree->reducible_nodes[i] = NULL;
    }

    return tree;
}

/* Create a new octree node */
octree_node_t *octree_node_create(void) {
    /* calloc: every child NULL, every counter zero */
    return (octree_node_t *)calloc(1, sizeof(octree_node_t));
}

/* Destroy an octree node recursively */
void octree_node_destroy(octree_node_t *node) {
    if (!node) return;

    for (int i = 0; i < 8; i++) {
        octree_node_t *child = node->children[i];
        if (!child) continue;

        /* a partial merge lets several slots share one leaf: free it once */
        int seen = 0;
        for (int j = 0; j < i; j++) {
            if (node->children[j] == child) { seen = 1; break; }
        }
        if (!seen) octree_node_destroy(child);
    }

    free(node);
}

/* Destroy the octree */
void octree_destroy(octree_t *tree) {
    if (!tree) return;

    if (tree->root) {
        octree_node_destroy(tree->root);
    }

    free(tree);
}

/* Merge all (leaf) children of a node into the node itself */
static void octree_merge_node(octree_t *tree, octree_node_t *node) {
    uint64 red_sum = 0, green_sum = 0, blue_sum = 0;

    for (int i = 0; i < 8; i++) {
        if (node->children[i]) {
            red_sum += node->children[i]->red_sum;
            green_sum += node->children[i]->green_sum;
            blue_sum += node->children[i]->blue_sum;

            if (node->children[i]->is_leaf) {
                tree->leaf_count--;
            }

            octree_node_destroy(node->children[i]);
            node->children[i] = NULL;
        }
    }

    /* Make this node a leaf (pixel_count already covers its subtree) */
    node->is_leaf = 1;
    node->red_sum = red_sum;
    node->green_sum = green_sum;
    node->blue_sum = blue_sum;
    tree->leaf_count++;
}

/* Merge only the (need + 1) smallest children of a node into one of them,
   lowering the leaf count by exactly `need`. The merged slots point at the
   surviving leaf, so lookups of their colors still land on it. */
static void octree_merge_partial(octree_t *tree, octree_node_t *node, uint32 need) {
    int slot[8], n = 0;

    for (int i = 0; i < 8; i++) {
        if (node->children[i]) slot[n++] = i;
    }

    /* order the child slots by pixel count, smallest first */
    for (int i = 1; i < n; i++) {
        int s = slot[i], j = i - 1;
        while (j >= 0 && node->children[slot[j]]->pixel_count > node->children[s]->pixel_count) {
            slot[j + 1] = slot[j];
            j--;
        }
        slot[j + 1] = s;
    }

    /* the largest of the chosen children absorbs the others */
    octree_node_t *target = node->children[slot[need]];
    for (uint32 i = 0; i < need; i++) {
        octree_node_t *child = node->children[slot[i]];
        target->red_sum += child->red_sum;
        target->green_sum += child->green_sum;
        target->blue_sum += child->blue_sum;
        target->pixel_count += child->pixel_count;
        free(child);
        node->children[slot[i]] = target;
    }
    tree->leaf_count -= need;
}

/* Add a color to the octree */
void octree_add_color(octree_t *tree, uint8 r, uint8 g, uint8 b) {
    octree_node_t **slot = &tree->root;

    for (uint32 depth = 0; ; depth++) {
        /* Create node if it doesn't exist */
        if (*slot == NULL) {
            if (!(*slot = octree_node_create())) return;

            if (depth >= tree->leaf_depth) {
                (*slot)->is_leaf = 1;
                tree->leaf_count++;
            } else {
                /* Add to reducible list */
                (*slot)->next = tree->reducible_nodes[depth];
                tree->reducible_nodes[depth] = *slot;
            }
        }

        octree_node_t *node = *slot;
        node->pixel_count++;

        /* If this is a leaf node, accumulate color */
        if (node->is_leaf) {
            node->red_sum += r;
            node->green_sum += g;
            node->blue_sum += b;
            break;
        }

        /* Determine which child to traverse */
        uint32 shift = 7 - depth;
        uint8 index = ((r >> shift) & 1) << 2 |
                      ((g >> shift) & 1) << 1 |
                      ((b >> shift) & 1);
        slot = &node->children[index];
    }

    /* Bound memory while building: fold the deepest level into leaves and
       stop growing below it (classic Gervautz-Purgathofer behaviour). */
    if (tree->leaf_count > BUILD_LEAF_CAP && tree->leaf_depth > 1) {
        uint32 level = tree->leaf_depth - 1;
        octree_node_t *node = tree->reducible_nodes[level];
        while (node) {
            octree_node_t *next = node->next;
            octree_merge_node(tree, node);
            node = next;
        }
        tree->reducible_nodes[level] = NULL;
        tree->leaf_depth = level;
    }
}

/* qsort helper: fewest pixels first */
static int compare_pixel_count(const void *a, const void *b) {
    uint32 pa = (*(octree_node_t * const *)a)->pixel_count;
    uint32 pb = (*(octree_node_t * const *)b)->pixel_count;
    return (pa > pb) - (pa < pb);
}

/* Reduce the octree to exactly max_colors leaves: deepest level first, and
   within a level the nodes covering the fewest pixels first. */
void octree_reduce(octree_t *tree, uint32 max_colors) {
    uint32 total = tree->leaf_count - max_colors;     /* merges needed */
    uint32 start = tree->leaf_count;

    for (int level = MAX_DEPTH - 1; level >= 0 && tree->leaf_count > max_colors; level--) {
        uint32 count = 0;
        for (octree_node_t *n = tree->reducible_nodes[level]; n; n = n->next) count++;
        if (count == 0) continue;

        octree_node_t **nodes = (octree_node_t **)malloc(count * sizeof(octree_node_t *));
        if (!nodes) return;
        count = 0;
        for (octree_node_t *n = tree->reducible_nodes[level]; n; n = n->next) nodes[count++] = n;
        qsort(nodes, count, sizeof(octree_node_t *), compare_pixel_count);

        /* nodes left unmerged here are never reduced again */
        tree->reducible_nodes[level] = NULL;

        for (uint32 i = 0; i < count && tree->leaf_count > max_colors; i++) {
            octree_node_t *node = nodes[i];
            uint32 k = 0;
            for (int c = 0; c < 8; c++) if (node->children[c]) k++;

            if (k >= 2 && tree->leaf_count - (k - 1) < max_colors)
                octree_merge_partial(tree, node, tree->leaf_count - max_colors);
            else
                octree_merge_node(tree, node);

            term_progress("Reducing", start - tree->leaf_count, total);
        }

        free(nodes);
    }
}

/* Build the color palette from the octree */
void octree_build_palette_recursive(octree_node_t *node, rgb_t *palette, uint32 *index) {
    if (!node) return;

    if (node->is_leaf) {
        /* Calculate average color for this node (once, even if shared) */
        if (node->pixel_count > 0 && !node->in_palette) {
            palette[*index].r = (uint8)(node->red_sum / node->pixel_count);
            palette[*index].g = (uint8)(node->green_sum / node->pixel_count);
            palette[*index].b = (uint8)(node->blue_sum / node->pixel_count);
            node->palette_index = *index;
            node->in_palette = 1;
            (*index)++;
        }
    } else {
        /* Recurse into children */
        for (int i = 0; i < 8; i++) {
            if (node->children[i]) {
                octree_build_palette_recursive(node->children[i], palette, index);
            }
        }
    }
}

void octree_build_palette(octree_t *tree, rgb_t *palette, uint32 *num_colors) {
    uint32 index = 0;
    octree_build_palette_recursive(tree->root, palette, &index);
    *num_colors = index;
}

/* Get the palette index for a given color */
void octree_get_palette_index(octree_node_t *node, uint8 r, uint8 g, uint8 b, uint32 depth, uint8 *index) {
    if (!node) {
        *index = 0;
        return;
    }

    if (node->is_leaf) {
        *index = node->palette_index;
        return;
    }

    /* Determine which child to traverse */
    uint32 shift = 7 - depth;
    uint8 child_index = ((r >> shift) & 1) << 2 |
                        ((g >> shift) & 1) << 1 |
                        ((b >> shift) & 1);

    if (node->children[child_index]) {
        octree_get_palette_index(node->children[child_index], r, g, b, depth + 1, index);
    } else {
        /* Find the first available child */
        for (int i = 0; i < 8; i++) {
            if (node->children[i]) {
                octree_get_palette_index(node->children[i], r, g, b, depth + 1, index);
                return;
            }
        }
        *index = 0;
    }
}

/* Quantize a 24-bit RGB image to an indexed color image; *initial and
   *final receive the leaf counts before and after reduction */
bitmap quantize_image(bitmap src, uint32 max_colors, int ditherStrength,
                      uint32 *initial, uint32 *final) {
    if (!src || src->format != BMF_RGB24) return NULL;

    /* Create octree */
    octree_t *tree = octree_create(max_colors);
    if (!tree) return NULL;

    /* Add all colors to the octree (dithered colors when dithering) */
    uint8 *data = src->data;
    uint32 idx = 0;
    for (uint32 y = 0; y < src->height; y++) {
        for (uint32 x = 0; x < src->width; x++, idx++) {
            int t = ditherStrength ? dither_offset(x, y, ditherStrength) : 0;
            octree_add_color(tree, clamp(data[idx * 3 + 0] + t),
                                   clamp(data[idx * 3 + 1] + t),
                                   clamp(data[idx * 3 + 2] + t));
        }
        term_progress("Building", y + 1, src->height);
    }
    *initial = tree->leaf_count;

    /* Now reduce tree to target size if needed */
    if (tree->leaf_count > max_colors)
        octree_reduce(tree, max_colors);
    *final = tree->leaf_count;

    /* Build the color palette */
    rgb_t palette[MAX_COLORS];
    uint32 num_colors = 0;
    octree_build_palette(tree, palette, &num_colors);

    /* Create the output indexed image */
    bitmap dst = bitmap_create(src->width, src->height, BMF_INDEXED8, true);
    if (!dst) {
        octree_destroy(tree);
        return NULL;
    }
    memcpy(dst->pal, palette, num_colors * sizeof(rgb_t));

    /* Map each pixel to its leaf's palette entry by walking the octree */
    idx = 0;
    for (uint32 y = 0; y < src->height; y++) {
        for (uint32 x = 0; x < src->width; x++, idx++) {
            int t = ditherStrength ? dither_offset(x, y, ditherStrength) : 0;
            uint8 palette_idx = 0;
            octree_get_palette_index(tree->root, clamp(data[idx * 3 + 0] + t),
                                                 clamp(data[idx * 3 + 1] + t),
                                                 clamp(data[idx * 3 + 2] + t),
                                     0, &palette_idx);
            dst->data[idx] = palette_idx;
        }
        term_progress("Mapping", y + 1, src->height);
    }

    octree_destroy(tree);
    return dst;
}

static void usage(void) {
    term_usage("octree", "input.bmp output.bmp [colors] [-d[1-9]]");
    term_option("input.bmp",   "24-bit Windows bitmap to reduce");
    term_option("output.bmp",  "8-bit indexed result");
    term_option("colors",      "palette size, 2-256 (default: 256)");
    term_option("-d, -dither", "ordered dithering, strength 2");
    term_option("-d1 .. -d9",  "ordered dithering with the given strength");
    putchar('\n');
}

/* Main program */
int main(int argc, char *argv[]) {
    const char *input_file = NULL, *output_file = NULL;
    uint32 max_colors = 256;
    int ditherStrength = 0;  /* 0=off, 1-9=strength levels */
    bool have_colors = false;
    clock_t start = clock();

    term_init();
    term_banner("OCTREE", "octree color quantization");

    /* arguments: input, output, optional color count, dither flag anywhere */
    for (int i = 1; i < argc; i++) {
        int d = dither_parse_flag(argv[i]);
        if (d > 0)
            ditherStrength = d;
        else if (d < 0 || argv[i][0] == '-')
            term_warn("unknown option '%s' ignored", argv[i]);
        else if (!input_file)
            input_file = argv[i];
        else if (!output_file)
            output_file = argv[i];
        else if (!have_colors) {
            char *end;
            long n = strtol(argv[i], &end, 10);
            have_colors = true;
            if (*end || n < 2 || n > MAX_COLORS)
                term_warn("colors must be 2-%d, got '%s': using 256", MAX_COLORS, argv[i]);
            else
                max_colors = (uint32) n;
        }
        else
            term_warn("extra argument '%s' ignored", argv[i]);
    }

    if (!output_file) {
        usage();
        return 1;
    }

    term_field("Input", "%s", input_file);
    term_field("Output", "%s", output_file);
    term_field("Colors", "%u", max_colors);
    if (ditherStrength)
        term_field("Dither", "on, strength %d", ditherStrength);
    else
        term_field("Dither", "off");
    putchar('\n');

    /* Load the input image */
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

    /* Quantize the image */
    uint32 initial = 0, final = 0;
    bitmap dst = quantize_image(src, max_colors, ditherStrength, &initial, &final);
    if (!dst) {
        term_error("not enough memory to quantize the image");
        bitmap_destroy(&src);
        return 1;
    }
    term_ok("%u octree colors reduced to %u", initial, final);

    /* Save the output image */
    term_step("Saving %s", output_file);
    if (!bmp_save(output_file, &dst)) {
        term_error("cannot write '%s'", output_file);
        bitmap_destroy(&src);
        bitmap_destroy(&dst);
        return 1;
    }
    term_done(start);
    putchar('\n');

    /* Clean up */
    bitmap_destroy(&src);
    bitmap_destroy(&dst);

    return 0;
}
