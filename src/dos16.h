#ifndef EP_DOS16_H
#define EP_DOS16_H
/* Talking to a 16-bit DOS PC directly. Only for the DOS version. */
#include <conio.h>
#include <i86.h>
#include <stdint.h>

/* A place in the first megabyte. */
#define FAR_PLACE(address) MK_FP((unsigned)((unsigned long)(address) >> 4), (unsigned)((address) & 15))
#define PEEK_BYTE(address) (*(volatile uint8_t __far *)FAR_PLACE(address))
#define PEEK_WORD(address) (*(volatile uint16_t __far *)FAR_PLACE(address))

void dos_begin(void); /* Takes over DOS's "Abort, Retry, Fail?": the program hears of its own failed calls, and is asked for its disk. */
int dos_has_386(void); /* 1 on a 386 or newer, 0 on an 8086, 8088, 80186 or 286. */
int dos_has_vga(void); /* 1 if there is a VGA card: only its BIOS answers the call that asks which card it is. */
void dos_idle(void);  /* Tells DOS that the program is waiting. */
#endif
