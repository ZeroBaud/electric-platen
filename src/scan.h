#ifndef EP_SCAN_H
#define EP_SCAN_H
/* Going through letters, which is most of the work of breaking lines. On DOS this is assembly language, which
   goes through a word about one and a half times as fast as compiled C on a slow 386. The C here is for other systems, and says exactly what the assembly does. */
#include <stdint.h>

/* How many bytes from the first on are above a space: the rest of a word. At most `count`. */
unsigned scan_word(const uint8_t *bytes, unsigned count);
/* How many bytes come before the first one that can end a paragraph, a line feed or a break; `count` if there is none. */
unsigned scan_to_mark(const uint8_t *bytes, unsigned count);

/* Counts printable bytes, including spaces, before a control byte. */
unsigned scan_printable(const uint8_t *bytes, unsigned count);

/* Last space's offset plus one in ordinary bytes, or zero if there is none. */
unsigned scan_last_space(const uint8_t *bytes, unsigned count);

/* The same backwards: how many bytes are left up to and with the last line feed or break, or 0 if there is none. */
unsigned scan_back_to_mark(const uint8_t *bytes, unsigned count);
/* How many of the bytes are spaces. */
unsigned scan_count_spaces(const uint8_t *bytes, unsigned count); /* There must be no control bytes among them. */

/* How many bytes from the first on are from 20h to 7Eh: those that printer_ready_widths() has widths for. */
unsigned scan_ascii(const uint8_t *bytes, unsigned count);

/* Fits ASCII widths within room; low word is count, high word is width used.
   Room is at most 32767. Subtract before adding, so even a 65535-unit
   letter cannot wrap the 16-bit sum; accepted sums never exceed room. */
uint32_t scan_widths(const uint8_t *bytes, const uint16_t *table, unsigned count, unsigned room);

#ifdef __WATCOMC__
/* ES:DI points at text; CX is bytes left; DX keeps the original count, then the result.
   Taking 20h away makes control bytes large too, so one compare is enough. */
#pragma aux scan_ascii = \
    "mov dx, cx" \
    "jcxz finished" \
    "next: mov al, es:[di]" \
    "sub al, 20h" \
    "cmp al, 5Eh" \
    "ja found" \
    "inc di" \
    "loop next" \
    "found: sub dx, cx" \
    "finished:" \
    __parm [__es __di] [__cx] __value [__dx] __modify __exact [__ax __cx __dx __di];

/* ES:DI is text, DS:SI the alphabet, CX remaining bytes, BX remaining room.
   BP is saved on the stack and holds the original count; DX accumulates width; AX indexes a letter.
   Reject non-ASCII bytes, compare a width before subtracting room, then
   advance text. Return consumed count in AX and width in DX (8088 only). */
#pragma aux scan_widths = \
    "push bp" \
    "mov bp, cx" \
    "xor dx, dx" \
    "jcxz finished" \
    "next: xor ax, ax" \
    "mov al, es:[di]" \
    "sub ax, 32" \
    "cmp ax, 94" \
    "ja finished" \
    "shl ax, 1" \
    "push bx" \
    "mov bx, ax" \
    "mov ax, [bx+si]" \
    "pop bx" \
    "cmp ax, bx" \
    "ja finished" \
    "sub bx, ax" \
    "add dx, ax" \
    "inc di" \
    "loop next" \
    "finished: mov ax, bp" \
    "sub ax, cx" \
    "pop bp" \
    __parm [__es __di] [__ds __si] [__cx] [__bx] __value [__dx __ax] __modify __exact [__ax __bx __cx __dx __di];

/* ES:DI points at text; CX is bytes left, and at the end the result. BX goes from the last byte down.
   0Ah is the line feed and 0Ch the break; most bytes are above both, so one compare is enough for them. */
#pragma aux scan_back_to_mark = \
    "jcxz finished" \
    "lea bx, [di-1]" \
    "add bx, cx" \
    "next: mov al, es:[bx]" \
    "cmp al, 0Ch" \
    "ja other" \
    "je finished" \
    "cmp al, 0Ah" \
    "je finished" \
    "other: dec bx" \
    "loop next" \
    "finished:" \
    __parm [__es __di] [__cx] __value [__cx] __modify __exact [__ax __bx __cx];

/* ES:DI points at text; CX is bytes left; AX counts. A compare sets the carry for a byte below 21h, and none here is below a space
   but control bytes, which callers leave out. So the carry is added without a jump. */
#pragma aux scan_count_spaces = \
    "xor ax, ax" \
    "jcxz finished" \
    "next: cmp byte ptr es:[di], 21h" \
    "adc ax, 0" \
    "inc di" \
    "loop next" \
    "finished:" \
    __parm [__es __di] [__cx] __value [__ax] __modify __exact [__ax __cx __di];

/* ES:DI is text, CX bytes remaining, DX offset plus one, AX last space.
   Examine each byte, remembering DX only for a space, then advance the pointer.
   All instructions are available on an 8088. */
#pragma aux scan_last_space = \
    "xor ax, ax" \
    "mov dx, 1" \
    "jcxz finished" \
    "next: cmp byte ptr es:[di], 20h" \
    "jne letter" \
    "mov ax, dx" \
    "letter: inc dx" \
    "inc di" \
    "loop next" \
    "finished:" \
    __parm [__es __di] [__cx] __value [__ax] __modify __exact [__ax __cx __dx __di];

/* ES:DI points at text; CX is bytes left; AX keeps the original count, then the result.
   Stop at a control byte; otherwise advance DI and decrease CX; subtract bytes left. */
#pragma aux scan_printable = \
    "mov ax, cx" \
    "jcxz finished" \
    "next: cmp byte ptr es:[di], 20h" \
    "jb found" \
    "inc di" \
    "dec cx" \
    "jnz next" \
    "found: sub ax, cx" \
    "finished:" \
    __parm [__es __di] [__cx] __value [__ax] __modify __exact [__ax __cx __di];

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
