/* Talking to a 16-bit DOS PC directly. */
#include "dos16.h"
#include <dos.h>
#include <string.h>

/* The linker's loader, which brings in the parts of EP.EXE that aren't always in memory, stands between these two names. */
extern char __far loader_begin, __far loader_end;
#pragma aux loader_begin "__LOVLINIT__"
#pragma aux loader_end "__OVLTAB__"

/* Where the loader's code begins and ends in memory, and the memory address of this program's own block in DOS. */
static uint32_t loader_from, loader_to;
static unsigned program_block;

/* The address of a place in the first megabyte. */
static uint32_t address_of(const void __far *place) { return ((uint32_t)FP_SEG(place) << 4) + FP_OFF(place); }

/* Says whether the call that DOS is working on came from the loader. DOS keeps the caller's registers on the caller's stack, and
   where that is at 2Eh in the program's block; after nine registers come the offset and segment of the call. */
static int loader_is_reading(void) {
    static unsigned __far *saved;
    static uint32_t caller;
    saved = *(unsigned __far *__far *)MK_FP(program_block, 0x2E);
    caller = ((uint32_t)saved[10] << 4) + saved[9];
    return caller >= loader_from && caller < loader_to;
}

/* Waits for a key in the BIOS, without the library, which can't be relied on while DOS is busy. */
static unsigned bios_key(void);
#pragma aux bios_key = "push bp" "xor ax,ax" "int 16h" "pop bp" value [ax] modify [bx cx dx si di];

/* Asks in the bottom row for the disk with EP.EXE, waits for Enter, and puts the row back. DOS is busy, so this uses only the video
   memory and the BIOS, and keeps nothing on the stack, which is DOS's own and small. The Makefile compiles this file for that. */
static void ask_for_program_disk(void) {
    static const char message[] = " Can't read EP.EXE. Put its disk back, then press Enter.";
    static uint16_t kept[132];
    static uint16_t __far *row;
    static unsigned column, columns;
    columns = PEEK_WORD(0x44A);
    if (columns > 132) columns = 132;
    row = (uint16_t __far *)MK_FP(0xB800, 0);
    row += PEEK_BYTE(0x484) * columns;
    for (column = 0; column < columns; ++column) {
        kept[column] = row[column];
        row[column] = 0x7000 | (column < sizeof message - 1 ? (uint8_t)message[column] : ' ');
    }
    while ((bios_key() & 0xFF) != 13) {}
    for (column = 0; column < columns; ++column) row[column] = kept[column];
}

/* DOS calls this when a disk can't be used. The program hears about its own calls and asks by itself. The loader would end the
   program, and with it the user's work, so its call is tried again until the disk is back. */
static int __far disk_problem(unsigned device_error, unsigned error, unsigned __far *device) {
    (void)device_error;
    (void)error;
    (void)device;
    if (!loader_is_reading()) return _HARDERR_FAIL;
    ask_for_program_disk();
    return _HARDERR_RETRY;
}

/* Finds the loader and the program's block, and takes over DOS's question. DOS puts its own back when the program ends. */
void dos_begin(void) {
    union REGS registers;
    registers.h.ah = 0x62;
    intdos(&registers, &registers);
    program_block = registers.w.bx;
    loader_from = address_of(&loader_begin);
    loader_to = address_of(&loader_end);
    _harderr(disk_problem);
}

/* The upper four of the processor's 16 flags. An 8086 has them always on, a 286 in real mode always off,
   and only from the 386 on can the three below the topmost be switched. This tries that, and puts the flags back. */
static unsigned switched_flags(void);
#pragma aux switched_flags = \
    "pushf" \
    "pushf" \
    "pop ax" \
    "and ax,0FFFh" \
    "push ax" \
    "popf" \
    "pushf" \
    "pop cx" \
    "or ax,7000h" \
    "push ax" \
    "popf" \
    "pushf" \
    "pop ax" \
    "popf" \
    "and ch,0F0h" \
    "and ah,0F0h" \
    "mov al,ch" \
    value [ax] modify [cx];

int dos_has_386(void) {
    const unsigned flags = switched_flags();
    const unsigned when_off = flags & 0xF0, when_on = flags >> 8;
    return when_off != 0xF0 && when_on != 0;
}

int dos_has_vga(void) {
    union REGPACK registers;
    memset(&registers, 0, sizeof registers);
    registers.x.ax = 0x1A00;
    intr(0x10, &registers);
    return registers.h.al == 0x1A;
}

void dos_idle(void) {
    union REGPACK registers;
    memset(&registers, 0, sizeof registers);
    intr(0x28, &registers);
}
