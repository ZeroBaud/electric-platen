#ifndef EP_SCAN_H
#define EP_SCAN_H
/* Going through letters, which is most of the work of breaking lines. On DOS this is assembly language, which
   goes through a word about one and a half times as fast as compiled C on a slow 386. The C here is for other systems, and says exactly what the assembly does. */
#include <stdint.h>

/* How many bytes from the first on are above a space: the rest of a word. At most `count`. */
unsigned scan_word(const uint8_t *bytes, unsigned count);
/* How many bytes come before the first one that can end a paragraph, a line feed or a break; `count` if there is none. */
unsigned scan_to_mark(const uint8_t *bytes, unsigned count);

#ifdef __WATCOMC__
#pragma aux scan_word = \
    "mov ax, cx" \
    "jcxz finished" \
    "next: cmp byte ptr es:[di], 20h" \
    "jbe found" \
    "inc di" \
    "dec cx" \
    "jnz next" \
    "found: sub ax, cx" \
    "finished:" \
    __parm [__es __di] [__cx] __value [__ax] __modify __exact [__ax __cx __di];
/* 0Ah is the line feed and 0Ch the break. */
#pragma aux scan_to_mark = \
    "mov dx, cx" \
    "jcxz finished" \
    "next: mov al, es:[di]" \
    "cmp al, 0Ch" \
    "ja other" \
    "je found" \
    "cmp al, 0Ah" \
    "je found" \
    "other: inc di" \
    "dec cx" \
    "jnz next" \
    "found: sub dx, cx" \
    "finished:" \
    __parm [__es __di] [__cx] __value [__dx] __modify __exact [__ax __cx __dx __di];
#endif
#endif
