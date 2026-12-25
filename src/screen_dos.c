/* DJGPP text-mode display: one saved image, no curses or drawing buffer. */
#include "screen.h"
#include "document.h"
#include "codepage.h"
#include "memory.h"
#include <dpmi.h>
#include <go32.h>
#include <pc.h>
#include <signal.h>
#include <sys/exceptn.h>
#include <sys/farptr.h>
#include <sys/movedata.h>

static unsigned short *saved_picture;
static unsigned long video_address;
static int screen_rows, screen_columns, active_page, monochrome;
static int enhanced_video, vga_video, enhanced_keyboard;
static int cursor_visible, cursor_row, cursor_column;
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
    /* Otherwise Ctrl+C and Ctrl+Break would end the program, and the document with it. */
    __djgpp_set_ctrl_c(0);
    signal(SIGINT, SIG_IGN);
    signal(SIGQUIT, SIG_IGN);
    enhanced_keyboard = (_farpeekb(_dos_ds, 0x496) & 0x10) != 0;
    blinking(0);
    cursor_visible = cursor_row = cursor_column = -1;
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

/* Mono adapters offer intensity and reverse instead of sixteen colors. */
static uint8_t video_colors(uint8_t colors) {
    if (monochrome) {
        unsigned foreground = colors & 15, background = colors >> 4;
        colors = (uint8_t)((background == LIGHT_GRAY || background == WHITE) ? 0x70 : 0x07);
        if (foreground >= 8) colors |= 8;
    }
    return colors;
}

/* ASCII letters need no code-page search; other letters use the shared table. */
static unsigned video_byte(uint32_t letter) {
    int byte = letter < 128 ? (int)letter : byte_from_letter(letter, 437);
    if (letter == 0x2193) return 25; /* The down arrow; video memory shows control bytes as pictures. */
    return byte < 32 || byte == 127 ? '?' : (unsigned)byte;
}

/* Write one cell directly into the active video page. */
void screen_letter(int row, int column, uint32_t letter, uint8_t colors) {
    unsigned short cell;
    if (!saved_picture || row < 0 || row >= screen_rows || column < 0 || column >= screen_columns)
        return;
    cell = (unsigned short)(video_byte(letter) | (unsigned)video_colors(colors) << 8);
    _farsetsel(_dos_ds);
    _farnspokew(video_address + ((unsigned long)row * screen_columns + column) * 2, cell);
}

/* Decode UTF-8 with one selector setup and one color conversion for the run. */
void screen_write(int row, int column, const char *text, size_t length, uint8_t colors) {
    size_t place = 0;
    unsigned attribute;
    unsigned long address;
    if (!saved_picture || row < 0 || row >= screen_rows || column >= screen_columns) return;
    attribute = (unsigned)video_colors(colors) << 8;
    _farsetsel(_dos_ds);
    address = video_address + ((unsigned long)row * screen_columns + (column < 0 ? 0 : column)) * 2;
    while (place < length && column < screen_columns) {
        size_t size = 1;
        uint32_t letter = (unsigned char)text[place];
        if (letter >= 128) letter = letter_at(text, length, place, &size);
        if (column >= 0) {
            _farnspokew(address, (unsigned short)(video_byte(letter) | attribute));
            address += 2;
        }
        ++column;
        place += size;
    }
}

/* Clip a horizontal run, translating its repeated letter just once. */
void screen_fill(int row, int column, int count, uint32_t letter, uint8_t colors) {
    unsigned short cell;
    unsigned long address;
    if (!saved_picture || row < 0 || row >= screen_rows || count <= 0) return;
    if (column < 0) {
        if (column <= -count) return;
        count += column; column = 0;
    }
    if (column >= screen_columns) return;
    if (count > screen_columns - column) count = screen_columns - column;
    cell = (unsigned short)(video_byte(letter) | (unsigned)video_colors(colors) << 8);
    address = video_address + ((unsigned long)row * screen_columns + column) * 2;
    _farsetsel(_dos_ds);
    while (count-- > 0) {
        _farnspokew(address, cell);
        address += 2;
    }
}

/* Position the hardware cursor or disable its scan lines through the BIOS. */
void screen_cursor(int row, int column)
{
    if (!saved_picture) return;
    if (row < 0) {
        if (cursor_visible != 0) video_call(0x0100, 0, 0x2000, 0);
        cursor_visible = 0;
        return;
    }
    if (row >= screen_rows || column < 0 || column >= screen_columns) return;
    /* Typing changes the position, but need not reset the BIOS cursor shape. */
    if (row != cursor_row || column != cursor_column) {
        video_call(0x0200, (unsigned short)(active_page << 8), 0,
                   (unsigned short)((row << 8) | column));
        cursor_row = row;
        cursor_column = column;
    }
    if (cursor_visible != 1) video_call(0x0100, 0, saved_cursor_shape & ~0x2000, 0);
    cursor_visible = 1;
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
    /* IBM PS/2 and PC BIOS Interface Technical Reference, April 1987,
       Scan Code/Character Code Combinations, section 4 (pp. 4-23 onward):
       https://bitsavers.trailing-edge.com/pdf/ibm/pc/ps2/PS2_and_PC_BIOS_Interface_Technical_Reference_Apr87.pdf
       Shift flags: BIOS data area 0040:0017 bits 0/1 (right/left Shift),
       also Ralf Brown's Interrupt List, MEMORY.LST, table M0010. */
    {
        static const char alt_letters[] = "qwertyuiop";
        static const char alt_middle[] = "asdfghjkl";
        static const char alt_bottom[] = "zxcvbnm";
        unsigned scan = registers.h.ah;
        if (!registers.h.al) {
            if (scan >= 0x10 && scan <= 0x19) return KEY_ALT + alt_letters[scan - 0x10];
            if (scan >= 0x1e && scan <= 0x26) return KEY_ALT + alt_middle[scan - 0x1e];
            if (scan >= 0x2c && scan <= 0x32) return KEY_ALT + alt_bottom[scan - 0x2c];
            if (scan >= 0x78 && scan <= 0x80) return KEY_ALT + '1' + scan - 0x78;
            if (scan == 0x81) return KEY_ALT + '0';
            if (scan == 0x0f) return KEY_SHIFT + 9;
            if (scan == 0x44) return KEY_F10;
        }
    }
    if (registers.h.al && (registers.h.al != 0xe0 || !registers.h.ah))
        return letter_from_byte(registers.h.al, 437);
    {
        uint32_t key, shifted = (_farpeekb(_dos_ds, 0x417) & 3) ? KEY_SHIFT : 0;
        switch (registers.h.ah) {
        case 0x48: key = KEY_UP; break;
        case 0x50: key = KEY_DOWN; break;
        case 0x4b: key = KEY_LEFT; break;
        case 0x4d: key = KEY_RIGHT; break;
        case 0x47: key = KEY_HOME; break;
        case 0x4f: key = KEY_END; break;
        case 0x49: key = KEY_PAGE_UP; break;
        case 0x51: key = KEY_PAGE_DOWN; break;
        case 0x77: key = KEY_CONTROL_HOME; break;
        case 0x75: key = KEY_CONTROL_END; break;
        case 0x53: return KEY_DELETE;
        default: return KEY_NONE;
        }
        return key + shifted;
    }
}
