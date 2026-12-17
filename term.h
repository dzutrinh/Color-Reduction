/* TERM.H: styled terminal output (ANSI colours, glyphs, progress bars)
 *
 * Colour is used only when the stream is a terminal, NO_COLOR is unset and
 * TERM is not "dumb"; CLICOLOR_FORCE=1 forces it on (e.g. MS-DOS with
 * ANSI.SYS loaded, where it is off by default). Piped output stays plain
 * ASCII with no escape codes and no progress bars.
 */
#ifndef __TERM_H__
#define __TERM_H__

#include <stdio.h>
#include <time.h>
#include "image.h"

#ifdef __cplusplus
extern "C" {
#endif

/* SGR colours: only 30-47 plus bold, so MS-DOS ANSI.SYS can show them too */
#define T_RESET     "0"
#define T_BOLD      "1"
#define T_GREY      "0;37"
#define T_RED       "1;31"
#define T_GREEN     "1;32"
#define T_YELLOW    "1;33"
#define T_BLUE      "1;34"
#define T_MAGENTA   "1;35"
#define T_CYAN      "1;36"
#define T_WHITE     "1;37"
#define T_BADGE     "1;37;45"   /* bright white on magenta */

void term_init(void);                       /* call once, first thing in main() */
bool term_color(FILE * f);                  /* colour enabled on this stream? */
void term_sgr(FILE * f, const char * code); /* emit a colour (no-op when off) */

/* high-level elements */
void term_banner(const char * name, const char * desc);
void term_field(const char * label, const char * fmt, ...);
void term_step(const char * fmt, ...);
void term_ok(const char * fmt, ...);
void term_warn(const char * fmt, ...);
void term_error(const char * fmt, ...);
void term_done(clock_t start);              /* "Done in N ms" */
void term_usage(const char * prog, const char * args);
void term_option(const char * flag, const char * desc);

/* progress bar on stdout: redraws only when the percentage changes and
   finishes the line itself once done == total */
void term_progress(const char * label, uint32 done, uint32 total);

#ifdef __cplusplus
}
#endif

#endif /* __TERM_H__ */
