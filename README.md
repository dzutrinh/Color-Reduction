## Color Reduction

Reduce color information (quantization) of a 24-bit RGB bitmap down to 8-bit palette-based bitmap.

This project includes three color quantization tools:
- **unipal**: Uniform palette quantization (8:8:4 RGB levels, i.e. 3:3:2 bits)
- **octree**: Octree color quantization (adaptive palette of 2-256 colors, pixels mapped through the octree)
- **colormatch**: Maps any image to any given palette, nearest color found with a k-d tree

### Compile

```
make
```

or 

```
mingw32-make	# for MinGW32/64 users
```

or 

```
makedos.bat		# MS-DOS target (DJGPP), builds all three tools
```

No external dependencies required; the code is plain C99. It was tested on **macOS Monterey** (clang) **Windows 10** (LLVM MinGW64) and **MS-DOS** (DJGPP).

### Usage

All tools read 24-bit Windows bitmaps (bottom-up or top-down) and write 8-bit indexed bitmaps. The dither flag can go anywhere on the command line:

* `-d` or `-dither`: 4x4 ordered (Bayer) dithering with strength 2
* `-d1` .. `-d9`: dithering with the given strength

Run a tool with no arguments to see its usage. Unknown options and extra arguments are reported as warnings, and every error exits with status 1.

#### Uniform Palette (unipal)

```
./unipal input.bmp [output.bmp] [-d[1-9]]
```

Whereas:

* `input.bmp`: image to be quantized, must be a 24-bit Windows bitmap.
* `output.bmp`: name of the file to store the output image (default: `output.bmp`).

#### Octree Quantization (octree)

```
./octree input.bmp output.bmp [colors] [-d[1-9]]
```

Whereas:

* `input.bmp`: 24-bit input image
* `output.bmp`: 8-bit output image
* `colors`: number of colors in the palette (2-256, default: 256); the output always has exactly this many unless the image has fewer distinct colors

See [OCTREE.md](OCTREE.md) for implementation details.

#### Color Matcher (colormatch)

```
./colormatch input.bmp palette.bmp output.bmp [-d[1-9]]
```

Whereas:

* `input.bmp`: 24-bit input image to remap
* `palette.bmp`: 1, 4 or 8-bit indexed image providing the palette (indices are kept as-is)
* `output.bmp`: 8-bit output image

This tool uses a k-d tree for O(log n) nearest color lookup, making it suitable for large palettes.

A sample 16-color EGA palette is included as `ega16.bmp`:

```
./colormatch lake.bmp ega16.bmp output.bmp -d6
```

### Terminal output

On a terminal the tools print colored output: a title badge, the settings, a line per step with a check mark for each result, yellow warnings and red errors (on stderr), and a gradient progress bar for each long stage.

| unipal | octree |
|---|---|
| ![unipal terminal output](./screenshots/term-unipal.png) | ![octree terminal output](./screenshots/term-octree.png) |
| **colormatch** | **usage (no arguments)** |
| ![colormatch terminal output](./screenshots/term-colormatch.png) | ![octree usage output](./screenshots/term-usage.png) |

* Output that is piped or redirected stays plain ASCII, with no escape codes and no progress bars.
* Set `NO_COLOR=1` (or use `TERM=dumb`) to turn colors off.
* Set `CLICOLOR_FORCE=1` to force colors on.
* **Windows 10+**: ANSI colors are enabled in the console automatically.
* **MS-DOS**: colors are off by default because they need `ANSI.SYS`; load it and set `CLICOLOR_FORCE=1` to turn them on. Code page 437 characters are used for the bars and symbols.

### Features

- **k-d tree acceleration**: `colormatch` uses a k-d tree with a redmean-weighted distance for nearest color lookup
- **Shared libraries**: Common functionality (BMP I/O, dithering, k-d tree, terminal output) in reusable modules
- **Bayer matrix dithering**: 4x4 ordered dithering, zero-mean, with adjustable strength
- **Octree**: exact color count, fewest-pixel nodes merged first, bounded memory while building
- **Robust BMP reader**: V3/V4/V5 headers, short palettes, top-down images, and size checks against malformed files

### Preview

Sample images: `test.bmp` (color gradient), `lake.bmp`, `lemtree.bmp` and `village.bmp`. The grids below were made from half-size copies so the dither patterns show at 1:1.

In every grid: **Left**: original; **Middle**: undithered; **Right**: dithered.

#### unipal (256 colors, `-d4`)

![unipal](./screenshots/unipal.png)

#### octree (16 colors, `-d3`)

![octree](./screenshots/octree.png)

#### colormatch (EGA 16-color palette `ega16.bmp`, `-d6`)

![colormatch](./screenshots/colormatch.png)
