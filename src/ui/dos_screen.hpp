#pragma once
// DOS-only bridge to PDCurses. Its window/screen bookkeeping follows
// pdcurses/refresh.c; video addressing and attributes follow dos/pdcdisp.c
// and dos/pdcscrn.c in the PDCurses tree supplied to the DOS build.
#if defined(__DJGPP__)
#include <curses.h>
#include <algorithm>
#include <cstring>
#include <dpmi.h>
#include <go32.h>
#include <sys/farptr.h>
#include <sys/movedata.h>
extern "C" {
extern bool pdc_direct_video, pdc_bogus_adapter;
extern unsigned pdc_video_seg, pdc_video_ofs;
extern int pdc_scrnmode;
extern short pdc_curstoreal[16];
void PDC_gotoyx(int, int);
}
namespace ep::ui::dos {
// Return [first,end) packed into low/high halves, or zero for an equal row.
// Convert the first unequal run; the caller repeats after its end. Equal gaps
// never reach video RAM, which is particularly slow on a real ISA display.
inline unsigned compare_cpp(const chtype* source, const chtype* previous,
                            unsigned short* packed, unsigned count,
                            const unsigned char* attributes, const chtype* alternate) {
    unsigned first = 0;
    while (first < count && source[first] == previous[first]) ++first;
    if (first == count) return 0;
    unsigned end = first + 1;
    while (end < count && source[end] != previous[end]) ++end;
    for (unsigned column = first; column < end; ++column) {
        const chtype cell = source[column];
        unsigned character = cell & 255;
        if ((cell & A_ALTCHARSET) && !(cell & 0xff80)) character = alternate[character] & 255;
        packed[column] = character | (unsigned(attributes[cell >> 16]) << 8);
    }
    return first | (end << 16);
}
// Write just the requested interval to the conventional-memory selector.
inline void write_cpp(const unsigned short* cells, unsigned address, unsigned count, unsigned selector) {
    for (unsigned column = 0; column < count; ++column)
        _farpokew(selector, address + column * 2, cells[column]);
}
// Whether two blocks of memory, counted in 32-bit words, hold the same.
inline unsigned same_cpp(const void* one, const void* other, unsigned count) {
    const auto* first = static_cast<const unsigned*>(one);
    const auto* second = static_cast<const unsigned*>(other);
    for (unsigned word = 0; word < count; ++word) if (first[word] != second[word]) return 0;
    return 1;
}
// Stop before NUL, controls or non-ASCII so the existing Unicode path handles them.
inline unsigned ascii_cpp(const void* text, chtype* cells, unsigned count, chtype attributes, unsigned width) {
    const auto* characters = static_cast<const unsigned char*>(text);
    unsigned length = 0;
    while (length < count) {
        unsigned character = 0;
        std::memcpy(&character, characters + length * width, width);
        if (character < 32 || character >= 127) break;
        cells[length++] = character | attributes;
    }
    return length;
}
extern "C" unsigned ep_dos_compare(const chtype*, const chtype*, unsigned short*, unsigned,
                                     const unsigned char*, const chtype*);
extern "C" void ep_dos_write(const unsigned short*, unsigned, unsigned, unsigned);
extern "C" unsigned ep_dos_same(const void*, const void*, unsigned);
extern "C" unsigned ep_dos_ascii(const void*, chtype*, unsigned, chtype, unsigned);
#if EP_ASSEMBLY
inline constexpr auto compare = ep_dos_compare;
inline constexpr auto raw_write = ep_dos_write;
inline constexpr auto same = ep_dos_same;
inline constexpr auto ascii = ep_dos_ascii;
#else
inline constexpr auto compare = compare_cpp;
inline constexpr auto raw_write = write_cpp;
inline constexpr auto same = same_cpp;
inline constexpr auto ascii = ascii_cpp;
#endif
// Direct writes must not overwrite the driver's saved cells below its pointer.
inline void write(const unsigned short* cells, unsigned address, unsigned count, unsigned selector) {
    ep::ui::dos_pointer.hide();
    raw_write(cells, address, count, selector);
}
// Cache every combination of PDCurses' sixteen attribute bits. Pair changes
// are detected directly, including init_pair calls made outside this header.
// Colour pairs redefined since the screen was last brought up to date. Cells that use them
// must be repainted although their character and pair are the same. PDCurses can't be relied
// on to say so: start_color(), called for every new scheme, makes it forget the old pairs.
struct ChangedPairs {
    bool changed[256] = {};
    bool any = false;
};
inline ChangedPairs changed_pairs;
inline const unsigned char* attribute_table() {
    static unsigned char table[65536];
    static short old_foreground[256], old_background[256];
    static short old_mapping[16];
    static attr_t old_capabilities = ~attr_t(0);
    // Nearly always nothing changed. One quick look at the whole pair list tells.
    static PDC_PAIR old_pairs[256];
    static bool filled = false;
    static_assert(sizeof old_pairs % sizeof(unsigned) == 0);
    if (filled && old_capabilities == SP->termattrs &&
        same(old_mapping, pdc_curstoreal, sizeof old_mapping / (sizeof(unsigned))) &&
        same(old_pairs, SP->atrtab, sizeof old_pairs / (sizeof(unsigned)))) return table;
    const bool all = old_capabilities != SP->termattrs ||
        std::memcmp(old_mapping, pdc_curstoreal, sizeof old_mapping);
    for (unsigned pair = 0; pair < 256; ++pair) {
        // pdcurses/color.c: pair_content returns these two fields verbatim.
        const short foreground = SP->atrtab[pair].f;
        const short background = SP->atrtab[pair].b;
        if (foreground < 0 || foreground > 15 || background < 0 || background > 15) {
            filled = false;
            return nullptr;
        }
        if (!all && old_foreground[pair] == foreground && old_background[pair] == background) continue;
        old_foreground[pair] = foreground;
        old_background[pair] = background;
        changed_pairs.changed[pair] = changed_pairs.any = true;
        for (unsigned flags = 0; flags < 256; flags += 16) {
            const chtype attributes = flags << 16;
            unsigned ink = pdc_curstoreal[(foreground | ((attributes & 0x00800000ul) ? 8 : 0)) & 15];
            unsigned paper = pdc_curstoreal[(background | ((attributes & A_BLINK) ? 8 : 0)) & 15];
            unsigned result;
            if (attributes & A_REVERSE)
                result = (SP->termattrs & A_BLINK) ?
                    (paper & 7) | (((ink & 7) | (paper & 8)) << 4) : paper | (ink << 4);
            else {
                if ((attributes & A_UNDERLINE) && (SP->termattrs & A_UNDERLINE)) ink = (ink & 8) | 1;
                result = ink | (paper << 4);
            }
            // The low four flag bits (ACS, lines and italic) do not change
            // DOS colour attributes in pdcdisp.c. Fill their sixteen aliases
            // together rather than calculating the same result sixteen times.
            std::fill_n(table + pair * 256 + flags, 16, static_cast<unsigned char>(result));
        }
    }
    old_capabilities = SP->termattrs;
    std::memcpy(old_mapping, pdc_curstoreal, sizeof old_mapping);
    std::memcpy(old_pairs, SP->atrtab, sizeof old_pairs);
    filled = true;
    return table;
}
// What the screen shows, as the PC's own character and attribute words. Scrolling moves
// these and sends them as one block, instead of comparing and converting every cell again.
struct ShownScreen {
    unsigned short cells[132 * 60];
    bool known = false;             // `cells` is what the last refresh left on the screen
    int moved_top = 0, moved_end = 0; // rows moved here but not yet on the screen; empty if equal
};
inline ShownScreen shown;
inline unsigned video_start() { return (pdc_video_seg << 4) + pdc_video_ofs; }
// Put moved rows on the screen, all at once.
inline void show_moved_rows() {
    if (shown.moved_end > shown.moved_top)
        write(shown.cells + shown.moved_top * COLS, video_start() + shown.moved_top * COLS * 2,
              (shown.moved_end - shown.moved_top) * COLS, _dos_ds);
    shown.moved_top = shown.moved_end = 0;
}
// PDCurses is about to draw by itself: give it the screen it expects, and look again afterwards.
inline void hand_over() {
    ep::ui::dos_pointer.hide();
    show_moved_rows();
    if (curscr && SP && SP->atrtab && SP->color_started && !SP->mono) {
        attribute_table();
        if (changed_pairs.any) curscr->_clear = TRUE; // It repaints everything then.
        changed_pairs = ChangedPairs();
    }
    shown.known = false;
}
// Prepare conversion tables during full redraws, before waiting for input.
// A lazy first fill on the first edit otherwise creates a visible typing stall.
inline int ordinary_refresh() {
    hand_over();
    const int result = wrefresh(stdscr);
    if (result == OK && SP && SP->atrtab && SP->color_started && !SP->mono)
        attribute_table();
    return result;
}
// Move rows top to bottom by `count`, up when positive, and leave the new rows blank. The
// screen itself changes at the next refresh. False if curses has to do it the usual way.
inline bool scroll_rows(int top, int bottom, int count) {
    const int height = bottom - top + 1, distance = count < 0 ? -count : count;
    if (!shown.known || shown.moved_end > shown.moved_top || !count || height < distance * 2 ||
        top < 0 || bottom >= LINES || curscr->_clear || stdscr->_clear) return false;
    for (int row = top; row <= bottom; ++row) if (curscr->_firstch[row] != -1) return false;
    // New rows still show their old text on the screen, so the screen's images must say so.
    const int new_top = count > 0 ? bottom - distance + 1 : top;
    const auto turn = [&](auto* list) {
        std::rotate(list + top, count > 0 ? list + top + distance : list + bottom + 1 - distance, list + bottom + 1);
    };
    for (WINDOW* image : {curscr, SP->lastscr}) {
        turn(image->_y);
        for (int row = new_top; row < new_top + distance; ++row)
            std::memcpy(image->_y[row], image->_y[row - count], COLS * sizeof(chtype));
    }
    turn(stdscr->_y);
    turn(stdscr->_firstch);
    turn(stdscr->_lastch);
    for (int row = new_top; row < new_top + distance; ++row) {
        std::fill_n(stdscr->_y[row], COLS, stdscr->_bkgd);
        stdscr->_firstch[row] = 0;
        stdscr->_lastch[row] = COLS - 1;
    }
    std::memmove(shown.cells + (count > 0 ? top : top + distance) * COLS,
                 shown.cells + (count > 0 ? top + distance : top) * COLS,
                 (height - distance) * COLS * sizeof(unsigned short));
    shown.moved_top = count > 0 ? top : top + distance;
    shown.moved_end = shown.moved_top + height - distance;
    return true;
}
// Keep normal refresh available for clear/endwin, unsupported modes and any
// pending virtual-screen work from another window. Those all go through hand_over().
inline int refresh_screen() {
    if (!SP || !stdscr || !curscr || !SP->lastscr || !SP->alive ||
        stdscr->_clear || curscr->_clear || SP->mono || !SP->color_started ||
        !pdc_direct_video || pdc_bogus_adapter || (pdc_scrnmode != 2 && pdc_scrnmode != 3) ||
        stdscr->_begx || stdscr->_begy || stdscr->_flags || SP->linesrippedoff || SP->slklines ||
        COLS < 1 || COLS > 132 || LINES < 1 || stdscr->_maxx != COLS || stdscr->_maxy != LINES ||
        curscr->_maxx != COLS || curscr->_maxy != LINES || SP->cols != COLS || SP->lines != LINES ||
        SP->lastscr->_maxx != COLS || SP->lastscr->_maxy != LINES ||
        pdc_video_ofs + unsigned(LINES * COLS * 2) > 65536)
        return ordinary_refresh();
    // BIOS data-area mode/width/page must agree with PDCurses' saved mode.
    // pdcscrn.c selects the segment (including DESQview's shadow segment);
    // pdcdisp.c addresses page zero and places its cursor on page zero.
    if ((_farpeekb(_dos_ds, 0x449) & 127) != unsigned(pdc_scrnmode) ||
        _farpeekw(_dos_ds, 0x44a) != COLS || _farpeekb(_dos_ds, 0x462) != 0 ||
        SP->resized || !SP->atrtab || SP->sel_start != -1 ||
        stdscr->_curx < 0 || stdscr->_curx >= COLS || stdscr->_cury < 0 || stdscr->_cury >= LINES)
        return ordinary_refresh();
    // Validate everything before touching a row, so a fallback is atomic.
    for (unsigned color = 0; color < 16; ++color)
        if (pdc_curstoreal[color] < 0 || pdc_curstoreal[color] > 15) return ordinary_refresh();
    bool changed = false;
    for (int row = 0; row < LINES; ++row) {
        if (curscr->_firstch[row] != -1 ||
            (stdscr->_firstch[row] != -1 && (stdscr->_firstch[row] < 0 ||
             stdscr->_lastch[row] < stdscr->_firstch[row] || stdscr->_lastch[row] >= COLS)))
            return ordinary_refresh();
        changed = changed || stdscr->_firstch[row] != -1;
    }
    const auto* attributes = attribute_table();
    if (!attributes) return ordinary_refresh();
    if (changed_pairs.any) {
        // Make the image of the screen differ wherever a redefined pair is showing: the
        // comparison below then repaints exactly those cells.
        for (int row = 0; row < LINES; ++row) {
            chtype* const showing = SP->lastscr->_y[row];
            int first = COLS, last = -1;
            for (int column = 0; column < COLS; ++column) {
                if (!changed_pairs.changed[showing[column] >> 24]) continue;
                showing[column] = ~showing[column];
                first = std::min(first, column);
                last = column;
            }
            if (last < 0) continue;
            stdscr->_firstch[row] = stdscr->_firstch[row] == -1 ? first : std::min<int>(stdscr->_firstch[row], first);
            stdscr->_lastch[row] = std::max<int>(stdscr->_lastch[row], last);
            changed = true;
        }
        changed_pairs = ChangedPairs();
    }
    if (changed && !shown.known) {
        // PDCurses drew last: take over what it left.
        ep::ui::dos_pointer.hide();
        dosmemget(video_start(), LINES * COLS * sizeof(unsigned short), shown.cells);
        shown.known = true;
    }
    // First bring moved rows up to date in memory, so that they reach the screen once and complete.
    const int moved_top = shown.moved_top, moved_end = shown.moved_end;
    for (int row = 0; row < LINES; ++row) {
        const int start = stdscr->_firstch[row];
        if (start == -1) continue;
        const unsigned count = stdscr->_lastch[row] - start + 1;
        const bool moved = row >= moved_top && row < moved_end;
        unsigned short* const cells = shown.cells + row * COLS + start;
        // Multiply once per row, rather than once for each changed run.
        // Real 386 multiply is slower than DOSBox's instruction count suggests.
        const unsigned video_address = video_start() + (row * COLS + start) * 2;
        unsigned examined = 0;
        while (examined < count) {
            const unsigned interval = compare(stdscr->_y[row] + start + examined,
                SP->lastscr->_y[row] + start + examined, cells + examined, count - examined, attributes, acs_map);
            if (!interval) break;
            const unsigned first = examined + (interval & 65535), end = examined + (interval >> 16);
            if (!moved) write(cells + first, video_address + first * 2, end - first, _dos_ds);
            std::memcpy(curscr->_y[row] + start + first, stdscr->_y[row] + start + first, (end - first) * sizeof(chtype));
            std::memcpy(SP->lastscr->_y[row] + start + first, stdscr->_y[row] + start + first, (end - first) * sizeof(chtype));
            examined = end;
        }
        stdscr->_firstch[row] = stdscr->_lastch[row] = -1;
    }
    show_moved_rows();
    if (!stdscr->_leaveit) {
        curscr->_cury = stdscr->_cury;
        curscr->_curx = stdscr->_curx;
    }
    // A hidden cursor may have moved only in the virtual image. Always place
    // it when visible, as doupdate does, including the first frame after a dialog.
    if (SP->visibility)
        PDC_gotoyx(curscr->_cury, curscr->_curx);
    SP->cursrow = curscr->_cury;
    SP->curscol = curscr->_curx;
    return OK;
}
}
// Linker wrapping avoids a refresh macro colliding with std::filesystem's
// directory_entry::refresh. Calls from PDCurses also use the same safe bridge.
extern "C" inline __attribute__((used)) int __wrap_refresh() {
    return ep::ui::dos::refresh_screen();
}
// PDCurses' key reading and dialogs may draw through these two directly.
extern "C" int __real_wrefresh(WINDOW*);
extern "C" inline __attribute__((used)) int __wrap_wrefresh(WINDOW* window) {
    ep::ui::dos::hand_over();
    return __real_wrefresh(window);
}
extern "C" int __real_doupdate();
extern "C" inline __attribute__((used)) int __wrap_doupdate() {
    ep::ui::dos::hand_over();
    return __real_doupdate();
}
#endif
