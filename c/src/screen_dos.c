/* DJGPP text-mode display: one saved image, no curses or drawing buffer. */
#include "screen.h"
#include "document.h"
#include "codepage.h"
#include "memory.h"
#include <dpmi.h>
#include <go32.h>
#include <pc.h>
#include <sys/farptr.h>
#include <sys/movedata.h>

static unsigned short *saved_picture;
static unsigned long video_address;
static int screen_rows, screen_columns, active_page, monochrome;
static int enhanced_video, vga_video, enhanced_keyboard;
static unsigned char saved_mode_control, saved_attribute_index, saved_attribute_mode;
static unsigned short saved_cursor_shape, saved_cursor_place;

/* Issue a BIOS video call with all unspecified registers zero. */
static void video_call(unsigned short function, unsigned short first,
                       unsigned short second, unsigned short third)
{
    __dpmi_regs registers = { 0 };
    registers.x.ax = function;
    registers.x.bx = first;
    registers.x.cx = second;
    registers.x.dx = third;
    __dpmi_int(0x10, &registers);
}

/* Change VGA blinking, preserving other attribute-controller bits.
   Reading 3BA/3DA resets the attribute index/data flip-flop. */
static void vga_attribute(unsigned char mode)
{
    inportb(monochrome ? 0x3ba : 0x3da);
    outportb(0x3c0, 0x10);
    outportb(0x3c0, mode);
    inportb(monochrome ? 0x3ba : 0x3da);
    outportb(0x3c0, saved_attribute_index);
}

/* Disable or restore blinking on VGA, EGA and older adapters. */
static void blinking(int restore)
{
    if (vga_video) {
        vga_attribute(restore ? saved_attribute_mode : saved_attribute_mode & ~8);
    } else if (enhanced_video) {
        video_call(0x1003, restore && (saved_mode_control & 0x20) ? 1 : 0, 0, 0);
    } else {
        outportb(monochrome ? 0x3b8 : 0x3d8,
                 restore ? saved_mode_control : saved_mode_control & ~0x20);
    }
}

/* Discover the BIOS text page and save it before altering the display. */
int screen_open(void)
{
    __dpmi_regs registers = { 0 };
    unsigned mode;
    size_t bytes;
    if (saved_picture) return 1;
    registers.h.ah = 0x0f;
    __dpmi_int(0x10, &registers);
    mode = registers.h.al & 0x7f;
    if (mode > 3 && mode != 7) return 0;
    monochrome = mode == 7;
    active_page = registers.h.bh;
    screen_columns = _farpeekw(_dos_ds, 0x44a);
    registers.x.ax = 0x1a00;
    __dpmi_int(0x10, &registers);
    vga_video = registers.h.al == 0x1a;
    registers.x.ax = 0x1200;
    registers.x.bx = 0xff10;
    __dpmi_int(0x10, &registers);
    enhanced_video = vga_video || registers.h.bh != 0xff;
    screen_rows = enhanced_video ? _farpeekb(_dos_ds, 0x484) + 1 : 25;
    if (screen_rows < 2 || screen_rows > 100 || screen_columns < 10 || screen_columns > 256)
        return 0;
    bytes = (size_t)screen_rows * screen_columns * 2;
    video_address = (monochrome ? 0xb0000UL : 0xb8000UL) + _farpeekw(_dos_ds, 0x44e);
    if (video_address + bytes > (monochrome ? 0xb8000UL : 0xc0000UL)) return 0;
    saved_picture = memory_resize(NULL, bytes);
    if (!saved_picture) return 0;
    dosmemget(video_address, bytes, saved_picture);
    registers.x.ax = 0x0300;
    registers.h.bh = (unsigned char)active_page;
    __dpmi_int(0x10, &registers);
    saved_cursor_shape = registers.x.cx;
    saved_cursor_place = registers.x.dx;
    saved_mode_control = _farpeekb(_dos_ds, 0x465);
    if (vga_video) {
        saved_attribute_index = inportb(0x3c0);
        inportb(monochrome ? 0x3ba : 0x3da);
        outportb(0x3c0, 0x10);
        saved_attribute_mode = inportb(0x3c1);
        outportb(0x3c0, saved_attribute_index);
    }
    enhanced_keyboard = (_farpeekb(_dos_ds, 0x496) & 0x10) != 0;
    blinking(0);
    screen_cursor(-1, 0);
    return 1;
}

/* Restore image, blinking and cursor; video mode and page never change. */
void screen_close(void)
{
    if (!saved_picture) return;
    dosmemput(saved_picture, (size_t)screen_rows * screen_columns * 2, video_address);
    blinking(1);
    video_call(0x0100, 0, saved_cursor_shape, 0);
    video_call(0x0200, (unsigned short)(active_page << 8), 0, saved_cursor_place);
    memory_free(saved_picture);
    saved_picture = NULL;
}

/* Return the geometry found in the BIOS data area. */
void screen_size(int *rows, int *columns)
{
    *rows = saved_picture ? screen_rows : 0;
    *columns = saved_picture ? screen_columns : 0;
}

/* Write Unicode as a CP437 cell directly into the active video page. */
void screen_letter(int row, int column, uint32_t letter, uint8_t colors)
{
    int byte;
    if (!saved_picture || row < 0 || row >= screen_rows || column < 0 || column >= screen_columns)
        return;
    byte = byte_from_letter(letter, 437);
    if (byte < 0 || byte < 32 || byte == 127) byte = '?';
    /* Mono adapters offer intensity and reverse instead of sixteen colors. */
    if (monochrome) {
        unsigned foreground = colors & 15, background = colors >> 4;
        colors = (uint8_t)((background == LIGHT_GRAY || background == WHITE) ? 0x70 : 0x07);
        if (foreground >= 8) colors |= 8;
    }
    _farpokew(_dos_ds, video_address + ((unsigned long)row * screen_columns + column) * 2,
              (unsigned short)(byte | (unsigned)colors << 8));
}

/* Decode UTF-8 directly, stopping at the right edge without a buffer. */
void screen_write(int row, int column, const char *text, size_t length, uint8_t colors)
{
    size_t place = 0;
    if (!saved_picture || row < 0 || row >= screen_rows) return;
    while (place < length && column < screen_columns) {
        size_t size;
        uint32_t letter = letter_at(text, length, place, &size);
        screen_letter(row, column++, letter, colors);
        place += size;
    }
}

/* Clip a horizontal run before writing its cells. */
void screen_fill(int row, int column, int count, uint32_t letter, uint8_t colors)
{
    if (!saved_picture || row < 0 || row >= screen_rows || count <= 0) return;
    if (column < 0) {
        if (column <= -count) return;
        count += column; column = 0;
    }
    if (column >= screen_columns) return;
    if (count > screen_columns - column) count = screen_columns - column;
    while (count-- > 0) screen_letter(row, column++, letter, colors);
}

/* Position the hardware cursor or disable its scan lines through the BIOS. */
void screen_cursor(int row, int column)
{
    if (!saved_picture) return;
    if (row < 0) { video_call(0x0100, 0, 0x2000, 0); return; }
    if (row >= screen_rows || column < 0 || column >= screen_columns) return;
    video_call(0x0200, (unsigned short)(active_page << 8), 0,
               (unsigned short)((row << 8) | column));
    video_call(0x0100, 0, saved_cursor_shape & ~0x2000, 0);
}

/* Writes are already visible; there is no pending drawing buffer. */
void screen_show(void)
{
}

/* Poll the BIOS keyboard, yielding the DPMI time slice while idle.
   INT 2F/1680 is the DPMI idle service (DPMI 1.0 specification). */
uint32_t screen_key(void)
{
    __dpmi_regs registers = { 0 };
    if (!saved_picture) return KEY_NONE;
    for (;;) {
        registers.h.ah = enhanced_keyboard ? 0x11 : 0x01;
        __dpmi_int(0x16, &registers);
        if (!(registers.x.flags & 0x40)) break;
        __dpmi_yield();
    }
    registers.h.ah = enhanced_keyboard ? 0x10 : 0x00;
    __dpmi_int(0x16, &registers);
    if (registers.h.al && (registers.h.al != 0xe0 || !registers.h.ah))
        return letter_from_byte(registers.h.al, 437);
    switch (registers.h.ah) {
    case 0x48: return KEY_UP;
    case 0x50: return KEY_DOWN;
    case 0x4b: return KEY_LEFT;
    case 0x4d: return KEY_RIGHT;
    case 0x47: return KEY_HOME;
    case 0x4f: return KEY_END;
    case 0x49: return KEY_PAGE_UP;
    case 0x51: return KEY_PAGE_DOWN;
    case 0x77: return KEY_CONTROL_HOME;
    case 0x75: return KEY_CONTROL_END;
    default: return KEY_NONE;
    }
}
