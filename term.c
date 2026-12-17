/* TERM.C: styled terminal output, see term.h */

#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200112L     /* fileno() and isatty() under -std=c99 */
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include "term.h"

#ifdef _WIN32
    #include <io.h>
    #include <windows.h>
    #define isatty  _isatty
    #define fileno  _fileno
    #ifndef ENABLE_VIRTUAL_TERMINAL_PROCESSING
        #define ENABLE_VIRTUAL_TERMINAL_PROCESSING 0x0004
    #endif
#else
    #include <unistd.h>
#endif

#if defined(__MSDOS__) || defined(__DJGPP__)
    #define TERM_DOS 1
#endif

#define BAR_WIDTH   30

/* per stream state: [0] = stdout, [1] = stderr */
static bool tty[2], color[2];

/* glyph set: UTF-8 on terminals, code page 437 on DOS, ASCII when piped */
typedef struct {
    const char *step, *ok, *warn, *err, *full, *empty, *rule, *times;
} glyphs_t;

#ifdef TERM_DOS
static const glyphs_t g_cp437 = { "\x10", "\xFB", "!", "x", "\xDB", "\xB0", "\xC4", "x" };
#else
static const glyphs_t g_utf8  = { "\xE2\x96\xB8", "\xE2\x9C\x94", "\xE2\x9A\xA0", "\xE2\x9C\x96",
                                  "\xE2\x96\x88", "\xE2\x96\x91", "\xE2\x94\x80", "\xC3\x97" };
#endif
static const glyphs_t g_ascii = { ">", "+", "!", "x", "#", "-", "-", "x" };
static const glyphs_t * g = &g_ascii;

static int idx(FILE * f) { return f == stderr; }

static bool want_color(FILE * f) {
    const char * s;

    if ((s = getenv("NO_COLOR")) && *s) return false;
    if ((s = getenv("CLICOLOR_FORCE")) && *s && strcmp(s, "0")) return true;
    if (!isatty(fileno(f))) return false;
    if ((s = getenv("TERM")) && !strcmp(s, "dumb")) return false;
#ifdef TERM_DOS
    return false;               /* needs ANSI.SYS: opt in with CLICOLOR_FORCE=1 */
#else
    return true;
#endif
}

#ifdef _WIN32
/* Windows 10+: turn on escape-code processing; false on older consoles */
static bool enable_vt(DWORD which) {
    HANDLE h = GetStdHandle(which);
    DWORD mode;
    if (h == INVALID_HANDLE_VALUE || !GetConsoleMode(h, &mode)) return false;
    return SetConsoleMode(h, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING) != 0;
}
#endif

void term_init(void) {
    tty[0] = isatty(fileno(stdout)) != 0;
    tty[1] = isatty(fileno(stderr)) != 0;
    color[0] = want_color(stdout);
    color[1] = want_color(stderr);

#ifdef _WIN32
    if (color[0] && tty[0] && !enable_vt(STD_OUTPUT_HANDLE)) color[0] = false;
    if (color[1] && tty[1] && !enable_vt(STD_ERROR_HANDLE))  color[1] = false;
    if (tty[0]) SetConsoleOutputCP(CP_UTF8);
#endif

#ifdef TERM_DOS
    if (tty[0]) g = &g_cp437;
#else
    if (tty[0]) g = &g_utf8;
#endif
}

bool term_color(FILE * f) {
    return color[idx(f)];
}

void term_sgr(FILE * f, const char * code) {
    if (color[idx(f)]) fprintf(f, "\033[%sm", code);
}

void term_banner(const char * name, const char * desc) {
    int n = (int) (strlen(name) + strlen(desc)) + 3;

    putchar('\n');
    if (color[0]) {
        term_sgr(stdout, T_BADGE);
        printf(" %s ", name);
        term_sgr(stdout, T_RESET);
    }
    else
        printf("[%s]", name);
    term_sgr(stdout, T_WHITE);
    printf(" %s\n", desc);
    term_sgr(stdout, T_MAGENTA);
    for (int i = 0; i < n; i++) fputs(g->rule, stdout);
    term_sgr(stdout, T_RESET);
    printf("\n");
}

void term_field(const char * label, const char * fmt, ...) {
    va_list ap;

    term_sgr(stdout, T_GREY);
    printf("  %-8s ", label);
    term_sgr(stdout, T_CYAN);
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    term_sgr(stdout, T_RESET);
    putchar('\n');
}

/* "  <glyph> text" in the given colour, text itself in bright white */
static void line(FILE * f, const char * col, const char * glyph,
                 const char * tag, const char * fmt, va_list ap) {
    fputs("  ", f);
    term_sgr(f, col);
    fputs(glyph, f);
    if (tag) fprintf(f, " %s", tag);
    term_sgr(f, color[idx(f)] ? T_WHITE : T_RESET);
    fputc(' ', f);
    vfprintf(f, fmt, ap);
    term_sgr(f, T_RESET);
    fputc('\n', f);
    fflush(f);
}

void term_step(const char * fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    line(stdout, T_CYAN, g->step, NULL, fmt, ap);
    va_end(ap);
}

void term_ok(const char * fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    line(stdout, T_GREEN, g->ok, NULL, fmt, ap);
    va_end(ap);
}

void term_warn(const char * fmt, ...) {
    va_list ap;
    fflush(stdout);
    va_start(ap, fmt);
    line(stderr, T_YELLOW, tty[1] ? g->warn : "!", "warning:", fmt, ap);
    va_end(ap);
}

void term_error(const char * fmt, ...) {
    va_list ap;
    fflush(stdout);
    va_start(ap, fmt);
    line(stderr, T_RED, tty[1] ? g->err : "x", "error:", fmt, ap);
    va_end(ap);
}

void term_done(clock_t start) {
    double secs = (double) (clock() - start) / CLOCKS_PER_SEC;
    if (secs < 1.0)
        term_ok("Done in %.0f ms", secs * 1000.0);
    else
        term_ok("Done in %.2f s", secs);
}

void term_usage(const char * prog, const char * args) {
    term_sgr(stdout, T_YELLOW);
    printf("  usage: ");
    term_sgr(stdout, T_WHITE);
    printf("%s ", prog);
    term_sgr(stdout, T_CYAN);
    printf("%s", args);
    term_sgr(stdout, T_RESET);
    printf("\n\n");
}

void term_option(const char * flag, const char * desc) {
    term_sgr(stdout, T_GREEN);
    printf("    %-14s", flag);
    term_sgr(stdout, T_GREY);
    printf(" %s", desc);
    term_sgr(stdout, T_RESET);
    putchar('\n');
}

#ifndef TERM_DOS
/* cyan-to-magenta 256-colour ramp for the bar (not on DOS: 16 colours) */
static const int ramp[] = { 51, 45, 39, 33, 27, 63, 99, 135, 171, 207 };
#endif

void term_progress(const char * label, uint32 done, uint32 total) {
    static int last = -1;
    int pct, fill;

    if (!tty[0] || total == 0) return;  /* nothing to animate when piped */

    pct = (int) ((uint64) done * 100 / total);
    if (pct == last) return;
    last = pct;
    fill = pct * BAR_WIDTH / 100;

    term_sgr(stdout, T_WHITE);
    printf("\r  %-11s ", label);
    for (int i = 0; i < BAR_WIDTH; i++) {
        if (i < fill) {
#ifdef TERM_DOS
            term_sgr(stdout, T_CYAN);
#else
            if (color[0])
                printf("\033[38;5;%dm", ramp[i * (int) (sizeof(ramp) / sizeof(ramp[0])) / BAR_WIDTH]);
#endif
            fputs(g->full, stdout);
        }
        else {
            term_sgr(stdout, T_GREY);
            fputs(g->empty, stdout);
        }
    }
    term_sgr(stdout, pct == 100 ? T_GREEN : T_YELLOW);
    printf(" %3d%%", pct);
    term_sgr(stdout, T_RESET);

    if (done >= total) {
        putchar('\n');
        last = -1;                      /* ready for the next bar */
    }
    fflush(stdout);
}
