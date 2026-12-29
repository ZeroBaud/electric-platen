/* Pictures on DOS. BIOS calls: IBM's video BIOS, interrupt 10h, functions 0, 10h, 11h, 12h and 1Ah.
   SVGA: VESA BIOS Extension 1.2, functions 4F00h, 4F01h, 4F02h and 4F05h (memory in banks at A000h).
   16 colors: four planes at A000h, chosen with the sequencer's map mask (port 3C4h, register 2). */
#include "graphic_screen.h"
#include "page_image.h"
#include "dos16.h"
#include "memory.h"
#include <string.h>

static int screen_width, screen_height, colors, opened;
static unsigned text_mode, text_rows, text_columns, text_height, text_cursor, cursor_shape, text_page;
static uint32_t granularity, window_size, stride;
static unsigned window_segment, window_number, current_bank;
static uint8_t mode_info[256];
static const uint32_t wanted[16] = {
    0,0x444444UL,0x777777UL,0xAAAAAAUL,0xDDDDDDUL,0xFFFFFFUL,0xFF0000UL,0x00FF00UL,
    0x0000FFUL,0xFFFF00UL,0x00FFFFUL,0xFF00FFUL,0x990000UL,0x009900UL,0x000099UL,0x009999UL
};
static uint8_t palette[16], palette_parts[16][3], has_colors;
/* For 16 colors: how each color is mixed from them. Each word has four dots side by side, one word for every fourth row.
 * Each of the four planes of the video memory has one bit of a dot's color: a word has four bits for each plane. */
static uint16_t *dither;
static unsigned few_color(uint8_t number, int row, int column);
static void mix_colors(int from, int until);

/* Four dots as such a word: from each dot's own color the bits for its place. */
static unsigned four_dots(const uint8_t *dots, const uint16_t *colors);
#pragma aux four_dots = \
    ".386" \
    "movzx ebx,bx" \
    "xor eax,eax" \
    "mov al,[si]" \
    "mov dx,es:[ebx+eax*2]" \
    "and dx,8888h" \
    "mov al,[si+1]" \
    "mov cx,es:[ebx+eax*2]" \
    "and cx,4444h" \
    "or dx,cx" \
    "mov al,[si+2]" \
    "mov cx,es:[ebx+eax*2]" \
    "and cx,2222h" \
    "or dx,cx" \
    "mov al,[si+3]" \
    "mov cx,es:[ebx+eax*2]" \
    "and cx,1111h" \
    "or dx,cx" \
    parm [ds si] [es bx] value [dx] modify [ax bx cx];

/* How many of the next groups of eight dots have only one color, the first dot's. */
static unsigned same_groups(const uint8_t *dots, unsigned groups, unsigned color_twice);
#pragma aux same_groups = \
    ".386" \
    "mov bx,cx" \
    "shl cx,2" \
    "cld" \
    "repe scasw" \
    "je all" \
    "inc cx" \
    "all: add cx,3" \
    "shr cx,2" \
    "sub bx,cx" \
    parm [es di] [cx] [ax] value [bx] modify [cx di];

/* Call the video BIOS with four word arguments. */
static unsigned video_call(unsigned function, unsigned value, unsigned count, unsigned place) {
    union REGS registers;
    memset(&registers, 0, sizeof registers);
    registers.w.ax = function;
    registers.w.bx = value;
    registers.w.cx = count;
    registers.w.dx = place;
    int86(0x10, &registers, &registers);
    return registers.w.ax;
}
/* Read one little-endian VESA mode information word. */
static unsigned mode_word(unsigned place) { return mode_info[place] | (unsigned)mode_info[place + 1] << 8; }
/* Ask VESA about a mode using an ordinary large-model far data buffer. */
static int mode_answer(unsigned mode) {
    union REGS registers;
    struct SREGS segments;
    memset(&registers, 0, sizeof registers); memset(&segments, 0, sizeof segments); memset(mode_info, 0, sizeof mode_info);
    registers.w.ax = 0x4F01; registers.w.cx = mode;
    registers.w.di = FP_OFF(mode_info); segments.es = FP_SEG(mode_info);
    int86x(0x10, &registers, &registers, &segments);
    return registers.w.ax == 0x004F;
}
/* Puts the four bits of a color into the four parts of a word. */
static uint16_t spread_bits(unsigned color) { return (uint16_t)((color & 1) | (color & 2) << 3 | (color & 4) << 6 | (color & 8) << 9); }

/* Set the reference palette through VGA attribute and DAC registers. */
static void load_palette(void) {
    unsigned number;
    for (number = 0; number < 16; ++number) {
        uint32_t color;
        palette[number] = nearest_page_color(wanted[number]);
        color = page_color(palette[number]);
        palette_parts[number][0] = (uint8_t)color; palette_parts[number][1] = (uint8_t)(color >> 8); palette_parts[number][2] = (uint8_t)(color >> 16);
    }
    has_colors = 0;
    mix_colors(0, PAGE_GRAYS);
    for (number = 0; number < (colors == 256 ? PAGE_COLORS : 16); ++number) {
        uint32_t color = page_color(colors == 256 ? (int)number : palette[number]);
        if (colors == 16) video_call(0x1000, number << 8 | number, 0, 0);
        outp(0x3C8, number); outp(0x3C9, (unsigned)(color >> 18 & 63));
        outp(0x3C9, (unsigned)(color >> 10 & 63)); outp(0x3C9, (unsigned)(color >> 2 & 63));
    }
}
/* The names in ep.ini, as in the C++ version. */
static const char *mode_name(unsigned mode) {
    return mode == 0x10 ? "640x350x16" : mode == 0x12 ? "640x480x16" : mode == 0x101 ? "640x480x256" : mode == 0x103 ? "800x600x256" : "1024x768x256";
}
/* 1 if there is a VGA card: only its BIOS answers this call. */
static int has_vga(void) { return (video_call(0x1A00, 0, 0, 0) & 255) == 0x1A; }

/* 1 if the card has a VESA mode with 256 colors whose memory is reached through a window of at most 64 KB. */
static int can_use(unsigned mode) {
    if (!mode_answer(mode) || (mode_word(0) & 0x11) != 0x11 || mode_info[24] != 1 || mode_info[25] != 8 || mode_info[27] != 4) return 0;
    if (!((mode_info[2] & 5) == 5 || (mode_info[3] & 5) == 5) || !mode_word(4) || !mode_word(6)) return 0;
    return mode_word(4) <= mode_word(6) && mode_word(6) <= 64;
}
const char *graphic_mode(int number) {
    unsigned mode;
    if (!dos_has_386() || !has_vga()) return NULL;
    if (number < 2) return mode_name(number ? 0x12 : 0x10);
    for (mode = 0x101; mode <= 0x105; mode += 2) if (can_use(mode) && number-- == 2) return mode_name(mode);
    return NULL;
}
/* Choose a VGA or VESA mode, noting the text mode for restoration. */
int graphic_open(const char *mode, const char **reason) {
    unsigned chosen = 0x12, candidate;
    int matched = mode && (!strcmp(mode, "640x350x16") || !strcmp(mode, "640x480x16"));
    union REGS registers;
    *reason = NULL;
    if (opened) return 1;
    if (!dos_has_386()) { *reason = "real pages need a 386"; return 0; }
    if (!has_vga()) { *reason = "this video card needs VGA graphics"; return 0; }
    if (mode && !strcmp(mode, "640x350x16")) chosen = 0x10;
    for (candidate = 0x101; candidate <= 0x105; candidate += 2) {
        if (!can_use(candidate)) continue;
        if (mode && !strcmp(mode, mode_name(candidate))) { chosen = candidate; matched = 1; }
        else if (!matched && candidate <= 0x103) chosen = candidate;
    }
    screen_width = chosen == 0x103 ? 800 : chosen == 0x105 ? 1024 : 640;
    screen_height = chosen == 0x10 ? 350 : chosen == 0x103 ? 600 : chosen == 0x105 ? 768 : 480;
    colors = chosen < 256 ? 16 : 256;
    if (colors == 256) {
        if (!mode_answer(chosen)) { *reason = "the VESA mode is no longer available"; return 0; }
        window_number = (mode_info[2] & 5) == 5 ? 0 : 1;
        window_segment = mode_word(window_number ? 10 : 8);
        granularity = (uint32_t)mode_word(4) * 1024;
        window_size = (uint32_t)mode_word(6) * 1024;
        stride = mode_word(16);
        if (!window_segment || stride < (unsigned)screen_width) { *reason = "unsupported VESA window"; return 0; }
    }
    text_mode = PEEK_BYTE(0x449) & 127; text_columns = PEEK_WORD(0x44A);
    text_rows = PEEK_BYTE(0x484) + 1; text_height = PEEK_WORD(0x485); text_page = PEEK_BYTE(0x462);
    if (text_columns != 80 || text_rows > 60) { *reason = "unsupported text screen size"; return 0; }
    if (colors == 16) {
        dither = memory_resize(NULL, 4 * PAGE_COLORS * sizeof *dither);
        if (!dither) { *reason = "not enough memory for the graphics palette"; return 0; }
    }
    memset(&registers, 0, sizeof registers); registers.h.ah = 3; registers.h.bh = (unsigned char)text_page;
    int86(0x10, &registers, &registers); text_cursor = registers.w.dx; cursor_shape = registers.w.cx;
    if (colors == 256 && video_call(0x4F02, chosen, 0, 0) != 0x004F) {
        opened = 1; graphic_close();
        *reason = "the video card could not enter graphics mode"; return 0;
    }
    if (colors == 16) video_call(chosen, 0, 0, 0);
    current_bank = 0xFFFF;
    opened = 1;
    load_palette();
    return 1;
}
/* Return the graphics width. */
int graphic_width(void) { return screen_width; }
/* Return the graphics height. */
int graphic_height(void) { return screen_height; }
int graphic_step(void) { return 1; }
void graphic_forget(void) {}
/* DOS graphics replaces every text row. */
int graphic_covers_text(void) { return 1; }
/* Select the closest of sixteen colors with the reference's ordered dithering. */
static unsigned few_color(uint8_t number, int row, int column) {
    static const signed char order[16] = {0,8,2,10,12,4,14,6,3,11,1,9,15,7,13,5};
    const uint32_t shown = page_color(number);
    uint32_t nearest = 0;
    unsigned choice, best = 0, part;
    int moved = (order[(row & 3) * 4 + (column & 3)] * 2 - 15) * 5, parts[3];
    for (choice = 0; choice < 16; ++choice) if (palette[choice] == number) return choice;
    if (number < 16) moved = 0;
    for (part = 0; part < 3; ++part) {
        parts[part] = (int)(shown >> part * 8 & 255) + moved;
        if (parts[part] < 0) parts[part] = 0;
        if (parts[part] > 255) parts[part] = 255;
    }
    for (choice = 0; choice < 16; ++choice) {
        uint32_t distance = 0;
        for (part = 0; part < 3; ++part) {
            const int difference = parts[part] - palette_parts[choice][part];
            const unsigned size = (unsigned)(difference < 0 ? -difference : difference);
            distance += size * size; /* At most 65025. */
        }
        if (!choice || distance < nearest) { nearest = distance; best = choice; }
    }
    return best;
}

/* Works out how some colors are mixed. */
static void mix_colors(int from, int until) {
    int number, row, column;
    if (!dither) return;
    for (number = from; number < until; ++number)
        for (row = 0; row < 4; ++row) {
            uint16_t four = 0;
            for (column = 0; column < 4; ++column) four = (uint16_t)(four << 1 | spread_bits(few_color((uint8_t)number, row, column)));
            dither[(size_t)row * PAGE_COLORS + (size_t)number] = four;
        }
}

/* The grays are always ready. The other colors take a while, so they are only mixed for a picture that has them. */
void graphic_use_colors(void) {
    if (!has_colors) mix_colors(PAGE_GRAYS, PAGE_COLORS);
    has_colors = 1;
}

/* Copy a row across VESA windows, using bank units of the reported granularity: to the screen, or from it. */
static int bank_row(uint8_t *dots, unsigned row, unsigned left, unsigned width, int is_reading) {
    uint32_t place = (uint32_t)row * stride + left;
    unsigned remaining = width;
    dots += left;
    while (remaining) {
        unsigned bank = (unsigned)(place / granularity), count;
        uint32_t inside = place - (uint32_t)bank * granularity, available = window_size - inside;
        count = available < remaining ? (unsigned)available : remaining;
        if (bank != current_bank) {
            if (video_call(0x4F05, window_number, 0, bank) != 0x004F) return 0;
            current_bank = bank;
        }
        if (is_reading) _fmemcpy(dots, MK_FP(window_segment, (unsigned)inside), count);
        else _fmemcpy(MK_FP(window_segment, (unsigned)inside), dots, count);
        dots += count; place += count; remaining -= count;
    }
    return 1;
}
/* Turns a row of dots into the bits of the four planes, 80 bytes for each. */
static void plan_row(const uint8_t *dots, const uint16_t *colors, uint8_t planes[4][80]) {
    int group = 0;
    while (group < 80) {
        const unsigned high = four_dots(dots, colors);
        unsigned low, same, plane;
        same = same_groups(dots, (unsigned)(80 - group), dots[0] * 0x101u);
        low = same ? high : four_dots(dots + 4, colors);
        if (!same) same = 1;
        for (plane = 0; plane < 4; ++plane) {
            const uint8_t bits = (uint8_t)((high >> plane * 4 & 15) << 4 | (low >> plane * 4 & 15));
            if (same == 1) planes[plane][group] = bits;
            else memset(planes[plane] + group, bits, same);
        }
        group += (int)same;
        dots += same * 8;
    }
}

/* Show some columns of the supplied strip in banked or planar video memory. */
int graphic_show_part(int row, int rows, int left, int width, const uint8_t *dots) {
    static uint8_t planes[4][80];
    unsigned plane;
    if (!opened || row < 0 || rows < 1 || row > screen_height - rows) return 0;
    for (; rows; --rows, ++row, dots += screen_width) {
        if (colors == 256) { if (!bank_row((uint8_t *)dots, (unsigned)row, (unsigned)left, (unsigned)width, 0)) return 0; continue; }
        plan_row(dots, dither + (size_t)(row & 3) * PAGE_COLORS, planes);
        for (plane = 0; plane < 4; ++plane) {
            outpw(0x3C4, (0x100U << plane) | 2);
            _fmemcpy(MK_FP(0xA000, (unsigned)row * 80 + (unsigned)left / 8), planes[plane] + left / 8, (unsigned)width / 8);
        }
    }
    if (colors == 16) outpw(0x3C4, 0x0F02);
    return 1;
}

/* Copies bytes one by one: in the video card's write mode 1 each stands for eight dots in all four planes. */
static void copy_bytes(void __far *to, const void __far *from, unsigned count);
#pragma aux copy_bytes = "cld" "rep movsb" parm [es di] [ds si] [cx] modify [cx si di];

/* The rows are moved in an order in which none is overwritten before it was read. */
int graphic_move(int from, int to, int rows, uint8_t *room, int room_rows) {
    const int is_down = to > from;
    int done, number;
    if (!opened || rows < 1 || room_rows < 1 || from < 0 || to < 0 || from > screen_height - rows || to > screen_height - rows) return 0;
    if (colors == 16) {
        outpw(0x3C4, 0x0F02);
        outpw(0x3CE, 0x0105); /* Write mode 1: a byte read is kept in the card, and written from there. */
        for (done = 0; done < rows; ++done) {
            number = is_down ? rows - 1 - done : done;
            copy_bytes(MK_FP(0xA000, (unsigned)(to + number) * 80), MK_FP(0xA000, (unsigned)(from + number) * 80), 80);
        }
        outpw(0x3CE, 0x0005);
        return 1;
    }
    if ((mode_info[2 + window_number] & 7) != 7) return 0; /* What the window shows can't be read. */
    for (done = 0; done < rows; done += room_rows) {
        const int count = rows - done < room_rows ? rows - done : room_rows, first = is_down ? rows - done - count : done;
        for (number = 0; number < count; ++number)
            if (!bank_row(room + (size_t)number * (size_t)screen_width, (unsigned)(from + first + number), 0, (unsigned)screen_width, 1)) return 0;
        for (number = 0; number < count; ++number)
            if (!bank_row(room + (size_t)number * (size_t)screen_width, (unsigned)(to + first + number), 0, (unsigned)screen_width, 0)) return 0;
    }
    return 1;
}
int graphic_show(int row, int rows, const uint8_t *dots) { return graphic_show_part(row, rows, 0, screen_width, dots); }
/* Restore the previous text mode, rows, active page and cursor. The caller draws the letters again. */
void graphic_close(void) {
    if (!opened) return;
    video_call(text_mode, 0, 0, 0);
    if (text_rows > 25) video_call(text_height == 8 ? 0x1112 : 0x1111, 0, 0, 0);
    video_call(0x1003, 0, 0, 0); video_call(0x0500 | text_page, 0, 0, 0);
    video_call(0x0100, 0, cursor_shape, 0); video_call(0x0200, text_page << 8, 0, text_cursor);
    memory_free(dither); dither = NULL;
    opened = 0;
}
