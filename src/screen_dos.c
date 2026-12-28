/* The text screen and keyboard of a DOS PC: writes straight into video memory. */
#include "screen.h"
#include "codepage.h"
#include "dos16.h"
#include "memory.h"
#include "mouse.h"
#include "utf8.h"
#include <signal.h>
#include <string.h>

static unsigned short *saved_picture;
static unsigned long video_address;
static int screen_rows, screen_columns, active_page, monochrome;
static int enhanced_video, vga_video, enhanced_keyboard;
static int cursor_visible, cursor_row, cursor_column;
static unsigned char saved_mode_control, saved_attribute_index, saved_attribute_mode;
static unsigned short saved_cursor_shape, saved_cursor_place;

/* The mouse driver's pointer. It is hidden once when something is drawn, because drawing under it would leave a wrong letter
   behind, and comes back when the mouse is used. The driver counts eight steps to a cell. */
static int has_mouse, has_wheel, pointer_hidden, mouse_in_use, hidden_row, hidden_column;
static int button_held, event_ready;
static MouseEvent next_event;

/* Asks the mouse driver, interrupt 33h: Microsoft Mouse Programmer's Reference, chapter "Mouse Function Calls". */
static void mouse_call(union REGPACK *registers, unsigned function, unsigned value) {
    memset(registers, 0, sizeof *registers);
    registers->x.ax = function;
    registers->x.bx = value;
    intr(0x33, registers);
}

static void hide_pointer(void) {
    union REGPACK registers;
    mouse_call(&registers, 3, 0);
    hidden_row = registers.x.dx >> 3;
    hidden_column = registers.x.cx >> 3;
    mouse_call(&registers, 2, 0);
    pointer_hidden = 1;
}

/* Everything that draws does this first. */
#define POINTER_AWAY() do { if (has_mouse && !pointer_hidden) hide_pointer(); } while (0)

/* Takes the mouse if a driver is loaded. Without one the interrupt leads nowhere or to a mere return. */
void screen_use_mouse(int wanted) {
    const uint8_t __far *driver = *(const uint8_t __far *__far *)MK_FP(0, 0x33 * 4);
    union REGPACK registers;
    if (!wanted) {
        POINTER_AWAY();
        has_mouse = 0;
        return;
    }
    if (!saved_picture || has_mouse || !driver || *driver == 0xCF) return;
    mouse_call(&registers, 0, 0);
    if (registers.x.ax != 0xFFFF) return;
    has_mouse = pointer_hidden = 1;
    button_held = event_ready = mouse_in_use = 0;
    memset(&registers, 0, sizeof registers); /* Some drivers know only 80 by 25. */
    registers.x.ax = 7;
    registers.x.dx = (unsigned short)(screen_columns * 8 - 1);
    intr(0x33, &registers);
    memset(&registers, 0, sizeof registers);
    registers.x.ax = 8;
    registers.x.dx = (unsigned short)(screen_rows * 8 - 1);
    intr(0x33, &registers);
    mouse_call(&registers, 0x1D, (unsigned)active_page);
    mouse_call(&registers, 0x11, 0); /* CuteMouse's wheel interface answers with these letters. */
    has_wheel = registers.x.ax == 0x574D;
    mouse_call(&registers, 3, 0);
    hidden_row = registers.x.dx >> 3;
    hidden_column = registers.x.cx >> 3;
}

static int alt_held, alt_alone, alt_tapped; /* Alt is down; no other key came since; it was let go alone. */

/* Looks whether the mouse did something, and notes it in `next_event`. The driver counts presses and releases, so a quick click
   isn't lost while the program is drawing. */
static int mouse_waiting(void) {
    union REGPACK registers, clicks;
    int row, column, wheel;
    if (!has_mouse || event_ready) return event_ready;
    mouse_call(&registers, 3, 0);
    row = registers.x.dx >> 3;
    column = registers.x.cx >> 3;
    wheel = has_wheel ? (signed char)registers.h.bh : 0;
    if (pointer_hidden && (mouse_in_use || row != hidden_row || column != hidden_column)) {
        mouse_call(&clicks, 1, 0);
        pointer_hidden = 0;
    }
    mouse_call(&clicks, button_held ? 6 : 5, 0);
    next_event.button = 1;
    if (clicks.x.bx || (button_held && !(registers.x.bx & 1))) {
        next_event.kind = button_held ? MOUSE_RELEASE : MOUSE_PRESS;
        if (clicks.x.bx) { row = clicks.x.dx >> 3; column = clicks.x.cx >> 3; }
        button_held = !button_held;
    } else if (button_held && (row != next_event.row || column != next_event.column)) next_event.kind = MOUSE_MOVE;
    else if (wheel) {
        next_event.kind = wheel < 0 ? MOUSE_WHEEL_UP : MOUSE_WHEEL_DOWN;
        next_event.button = 0;
    } else return 0;
    next_event.row = row;
    next_event.column = column;
    next_event.shift = (PEEK_BYTE(0x417) & 3) != 0;
    return event_ready = 1;
}

/* Issue a BIOS video call with all unspecified registers zero. */
static void video_call(unsigned short function, unsigned short first,
                       unsigned short second, unsigned short third)
{
    union REGPACK registers;
    memset(&registers, 0, sizeof registers);
    registers.x.ax = function;
    registers.x.bx = first;
    registers.x.cx = second;
    registers.x.dx = third;
    intr(0x10, &registers);
}

/* Change VGA blinking, preserving other attribute-controller bits.
   Reading 3BA/3DA resets the attribute index/data flip-flop. */
static void vga_attribute(unsigned char mode)
{
    inp(monochrome ? 0x3ba : 0x3da);
    outp(0x3c0, 0x10);
    outp(0x3c0, mode);
    inp(monochrome ? 0x3ba : 0x3da);
    outp(0x3c0, saved_attribute_index);
}

/* Disable or restore blinking on VGA, EGA and older adapters. */
static void blinking(int restore)
{
    if (vga_video) {
        vga_attribute(restore ? saved_attribute_mode : saved_attribute_mode & ~8);
    } else if (enhanced_video) {
        video_call(0x1003, restore && (saved_mode_control & 0x20) ? 1 : 0, 0, 0);
    } else {
        outp(monochrome ? 0x3b8 : 0x3d8,
                 restore ? saved_mode_control : saved_mode_control & ~0x20);
    }
}

/* Which of the VGA's 256 colors shows for each of the sixteen: the BIOS says so for one at a time. */
static unsigned char color_places[16], saved_colors[16][3];

/* Remembers the screen's sixteen colors. The BIOS reads and sets them, not this program itself: DOSBox-X's TrueType screen doesn't
   notice colors that are written to the card directly. */
static void save_colors(void)
{
    union REGPACK registers;
    int number;
    for (number = 0; number < 16; ++number) {
        memset(&registers, 0, sizeof registers);
        registers.x.ax = 0x1007;
        registers.h.bl = (unsigned char)number;
        intr(0x10, &registers);
        color_places[number] = registers.h.bh;
        memset(&registers, 0, sizeof registers);
        registers.x.ax = 0x1015;
        registers.x.bx = color_places[number];
        intr(0x10, &registers);
        saved_colors[number][0] = registers.h.dh;
        saved_colors[number][1] = registers.h.ch;
        saved_colors[number][2] = registers.h.cl;
    }
}

/* Puts sixteen colors on a VGA screen. Its parts of red, green and blue go from 0 to 63. */
static void load_colors(const unsigned char (*colors)[3], int shift)
{
    int number;
    for (number = 0; number < 16; ++number) {
        const unsigned char *color = colors[number];
        video_call(0x1010, color_places[number], (unsigned short)((color[1] >> shift) << 8 | color[2] >> shift),
                   (unsigned short)((color[0] >> shift) << 8));
    }
}

/* Discover the BIOS text page and save it before altering the display. */
int screen_open(void)
{
    union REGPACK registers;
    unsigned mode;
    size_t bytes;
    memset(&registers, 0, sizeof registers);
    if (saved_picture) return 1;
    registers.h.ah = 0x0f;
    intr(0x10, &registers);
    mode = registers.h.al & 0x7f;
    if (mode > 3 && mode != 7) return 0;
    monochrome = mode == 7;
    active_page = registers.h.bh;
    screen_columns = PEEK_WORD(0x44a);
    registers.x.ax = 0x1a00;
    intr(0x10, &registers);
    vga_video = registers.h.al == 0x1a;
    registers.x.ax = 0x1200;
    registers.x.bx = 0xff10;
    intr(0x10, &registers);
    enhanced_video = vga_video || registers.h.bh != 0xff;
    screen_rows = enhanced_video ? PEEK_BYTE(0x484) + 1 : 25;
    if (screen_rows < 2 || screen_rows > 100 || screen_columns < 10 || screen_columns > 256)
        return 0;
    bytes = (size_t)screen_rows * screen_columns * 2;
    video_address = (monochrome ? 0xb0000UL : 0xb8000UL) + PEEK_WORD(0x44e);
    if (video_address + bytes > (monochrome ? 0xb8000UL : 0xc0000UL)) return 0;
    saved_picture = memory_resize(NULL, bytes);
    if (!saved_picture) return 0;
    _fmemcpy(saved_picture, FAR_PLACE(video_address), bytes);
    registers.x.ax = 0x0300;
    registers.h.bh = (unsigned char)active_page;
    intr(0x10, &registers);
    saved_cursor_shape = registers.x.cx;
    saved_cursor_place = registers.x.dx;
    saved_mode_control = PEEK_BYTE(0x465);
    if (vga_video) {
        saved_attribute_index = inp(0x3c0);
        inp(monochrome ? 0x3ba : 0x3da);
        outp(0x3c0, 0x10);
        saved_attribute_mode = inp(0x3c1);
        inp(monochrome ? 0x3ba : 0x3da); /* Otherwise the next number would be taken as the mode. */
        outp(0x3c0, saved_attribute_index);
    }
    /* Otherwise Ctrl+C and Ctrl+Break would end the program, and the document with it. */
    signal(SIGINT, SIG_IGN);
    signal(SIGBREAK, SIG_IGN);
    enhanced_keyboard = (PEEK_BYTE(0x496) & 0x10) != 0;
    blinking(0);
    colors_choose(vga_video && !monochrome);
    if (vga_video && !monochrome) {
        save_colors();
        load_colors(wanted_colors, 2);
    }
    cursor_visible = cursor_row = cursor_column = -1;
    screen_cursor(-1, 0);
    return 1;
}

/* VGA permits each scheme to replace its own sixteen RGB colours. */
void screen_refresh_colors(void) {
    if (saved_picture && vga_video && !monochrome) load_colors(wanted_colors,2);
}

/* Restore image, blinking and cursor; video mode and page never change. */
void screen_close(void)
{
    if (!saved_picture) return;
    screen_use_mouse(0);
    _fmemcpy(FAR_PLACE(video_address), saved_picture, (size_t)screen_rows * screen_columns * 2);
    if (vga_video && !monochrome) load_colors(saved_colors, 0);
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
static uint8_t video_colors(Colors colors) {
    if (monochrome) {
        unsigned foreground = colors & 15, background = colors >> 4 & 15;
        colors = (Colors)((background == 7 || background == 15) ? 0x70 : 0x07);
        if (foreground >= 8) colors |= 8;
    }
    return (uint8_t)colors;
}

/* ASCII letters need no code-page search; other letters use the shared table. */
static unsigned video_byte(uint32_t letter) {
    /* Video memory shows control bytes as pictures, and some letters need a stand-in. */
    static const uint16_t pictures[][2] = {
        {0x2022, 7}, {0x25BA, 16}, {0x25C4, 17}, {0x2191, 24}, {0x2193, 25}, {0x2192, 26}, {0x2190, 27}, {0x2194, 29},
        {0x25BC, 31}, {0x258F, 179}, {0x2595, 179}, {0x2581, 196}, {0x2594, 196}, {0x00D7, 'x'},
        {0x25CF, 7}, {0x25C9, 7}, {0x25CB, 9}, {0x25B8, '>'}, {0x25CA, 4}, {0x25AA, 254}, {0x2302, 127}, {0x2026, '.'}
    };
    int byte, number;
    if (letter < 128) byte = (int)letter;
    else {
        for (number = 0; number < sizeof pictures / sizeof *pictures; ++number)
            if (pictures[number][0] == letter) return pictures[number][1];
        byte = byte_from_letter(letter, 437);
    }
    return byte < 32 || byte == 127 ? '?' : (unsigned)byte;
}

/* Write one cell directly into the active video page. */
void screen_letter(int row, int column, uint32_t letter, Colors colors) {
    unsigned short cell;
    if (!saved_picture || row < 0 || row >= screen_rows || column < 0 || column >= screen_columns)
        return;
    POINTER_AWAY();
    cell = (unsigned short)(video_byte(letter) | (unsigned)video_colors(colors) << 8);
    PEEK_WORD(video_address + ((unsigned long)row * screen_columns + column) * 2) = cell;
}

/* Writes a UTF-8 text in one color. */
void screen_write(int row, int column, const char *text, size_t length, Colors colors) {
    size_t place = 0;
    unsigned attribute;
    unsigned long address;
    if (!saved_picture || row < 0 || row >= screen_rows || column >= screen_columns) return;
    POINTER_AWAY();
    attribute = (unsigned)video_colors(colors) << 8;
    address = video_address + ((unsigned long)row * screen_columns + (column < 0 ? 0 : column)) * 2;
    while (place < length && column < screen_columns) {
        size_t size = 1;
        uint32_t letter = (unsigned char)text[place];
        if (letter >= 128) letter = letter_at(text, length, place, &size);
        if (column >= 0) {
            PEEK_WORD(address) = (unsigned short)(video_byte(letter) | attribute);
            address += 2;
        }
        ++column;
        place += size;
    }
}

/* The PC's own letters are code page 437, so most bytes go to the screen as they are. */
void screen_bytes(int row, int column, const uint8_t *bytes, unsigned count, int code_page, Colors colors) {
    uint16_t __far *cell;
    unsigned attribute;
    if (!saved_picture || row < 0 || row >= screen_rows || column < 0 || column >= screen_columns) return;
    if (count > (unsigned)(screen_columns - column)) count = (unsigned)(screen_columns - column);
    POINTER_AWAY();
    attribute = (unsigned)video_colors(colors) << 8;
    cell = (uint16_t __far *)FAR_PLACE(video_address) + (row * screen_columns + column);
    for (; count; --count, ++bytes, ++cell)
        *cell = (uint16_t)(attribute | (code_page == 437 || *bytes < 128 ? *bytes : video_byte(letter_from_byte(*bytes, code_page))));
}

/* Clip a horizontal run, translating its repeated letter just once. */
void screen_fill(int row, int column, int count, uint32_t letter, Colors colors) {
    unsigned short cell;
    uint16_t __far *place;
    if (!saved_picture || row < 0 || row >= screen_rows || count <= 0) return;
    if (column < 0) {
        if (column <= -count) return;
        count += column; column = 0;
    }
    if (column >= screen_columns) return;
    if (count > screen_columns - column) count = screen_columns - column;
    POINTER_AWAY();
    cell = (unsigned short)(video_byte(letter) | (unsigned)video_colors(colors) << 8);
    place = (uint16_t __far *)FAR_PLACE(video_address) + (row * screen_columns + column);
    while (count-- > 0) *place++ = cell;
}

/* Puts a pattern in the spaces. */
void screen_shade(int row, int column, int count, int percent)
{
    unsigned char __far *place;
    const unsigned char pattern = percent < 34 ? 176 : percent < 67 ? 177 : 178;
    if (!saved_picture || row < 0 || row >= screen_rows || column < 0) return;
    POINTER_AWAY();
    if (count > screen_columns - column) count = screen_columns - column;
    place = (unsigned char __far *)FAR_PLACE(video_address + ((unsigned long)row * screen_columns + column) * 2);
    for (; count > 0; --count, place += 2) if (*place == ' ') *place = pattern;
}

/* Changes the colors of letters that are on the screen already. */
void screen_recolor(int row, int column, int count, Colors colors)
{
    unsigned char __far *place;
    if (!saved_picture || row < 0 || row >= screen_rows || column < 0) return;
    POINTER_AWAY();
    if (count > screen_columns - column) count = screen_columns - column;
    place = (unsigned char __far *)FAR_PLACE(video_address + ((unsigned long)row * screen_columns + column) * 2 + 1);
    for (; count > 0; --count, place += 2) *place = video_colors(colors);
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

/* 1 if the BIOS has a key. */
static int key_waiting(void)
{
    union REGPACK registers;
    memset(&registers, 0, sizeof registers);
    registers.h.ah = enhanced_keyboard ? 0x11 : 0x01;
    intr(0x16, &registers);
    return !(registers.x.flags & 0x40);
}

/* 1 if Alt was pressed and let go with no other key, which opens the menus. The BIOS makes no key of that, but
   keeps the state of Alt in bit 3 of 0040:0017. Alt with digits types a letter on release: that key is waiting then. */
static int alt_was_tapped(void)
{
    const int is_down = (PEEK_BYTE(0x417) & 8) != 0;
    if (is_down && !alt_held) alt_alone = 1;
    if (!is_down && alt_held && alt_alone && !key_waiting()) alt_tapped = 1;
    alt_held = is_down;
    return alt_tapped;
}

int screen_key_waiting(void) { return !saved_picture || key_waiting() || alt_was_tapped() || mouse_waiting(); }

/* The BIOS counts 18.2 times a second at 0040:006C, so 2 in a tenth are near enough. */
int screen_key_within(int tenths)
{
    const unsigned start = PEEK_WORD(0x46c);
    while (!screen_key_waiting()) {
        if ((unsigned)(PEEK_WORD(0x46c) - start) >= (unsigned)tenths * 2) return 0;
        dos_idle();
    }
    return 1;
}

/* Asks the BIOS for a key until there is one. */
uint32_t screen_key(void)
{
    union REGPACK registers;
    memset(&registers, 0, sizeof registers);
    if (!saved_picture) return KEY_NONE;
    while (!screen_key_waiting()) dos_idle();
    mouse_in_use = !key_waiting();
    alt_alone = 0;
    if (mouse_in_use && alt_tapped) {
        mouse_in_use = alt_tapped = 0;
        return KEY_F10;
    }
    alt_tapped = 0;
    if (mouse_in_use) {
        mouse = next_event;
        event_ready = 0;
        mouse_pair_clicks((uint32_t)PEEK_WORD(0x46c) * 55);
        return KEY_MOUSE;
    }
    registers.h.ah = enhanced_keyboard ? 0x10 : 0x00;
    intr(0x16, &registers);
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
            if (scan == 0x3b) return KEY_F1;
            if (scan == 0x3c) return KEY_F2;
            if (scan == 0x3d) return KEY_F3;
            if (scan == 0x3e) return KEY_F4;
        }
    }
    if (registers.h.al == 8 && registers.h.ah == 0x23) return KEY_CONTROL_BACKSPACE; /* The H key, not Backspace. */
    if (registers.h.al == 9 && registers.h.ah == 0x17) return 20; /* Ctrl+I isn't Tab here: italic, as Ctrl+T. */
    if (registers.h.al && (registers.h.al != 0xe0 || !registers.h.ah))
        return letter_from_byte(registers.h.al, 437);
    {
        uint32_t key, shifted = (PEEK_BYTE(0x417) & 3) ? KEY_SHIFT : 0;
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
        case 0x73: key = KEY_CONTROL_LEFT; break;
        case 0x74: key = KEY_CONTROL_RIGHT; break;
        case 0x53: return KEY_DELETE;
        default: return KEY_NONE;
        }
        return key + shifted;
    }
}
