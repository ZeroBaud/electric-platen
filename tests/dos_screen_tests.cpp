// Standalone DOS tests: no document data or real printer is used.
#include "ui/curses.hpp"
#include "ui/tui_parts.hpp"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <vector>
using namespace ep::ui::dos;
static unsigned random_state = 0x386;
static unsigned random_value() {
    random_state = random_state * 1664525u + 1013904223u;
    return random_state;
}
static void require(bool condition, const char* message) {
    if (!condition) { endwin(); std::printf("FAIL: %s\n", message); std::exit(1); }
}
#if EP_ASSEMBLY
// Call a loop with six cdecl argument slots and either entry direction flag.
// EBP/EBX/ESI/EDI hold sentinels across the call. Restore the caller's flags
// before reentering C++, which requires DF clear. EAX returns the ABI verdict.
extern "C" unsigned ep_probe(void*, const unsigned*, unsigned);
asm(R"(
.text
.globl _ep_probe
_ep_probe:
 pushfl
 pushl %ebp
 pushl %ebx
 pushl %esi
 pushl %edi
 subl $24,%esp
 movl 52(%esp),%esi
 movl %esp,%edi
 movl $6,%ecx
 cld
 rep movsl
 movl $0x12345678,%ebp
 movl $0x23456789,%ebx
 movl $0x34567890,%esi
 movl $0x45678901,%edi
 cmpl $0,56(%esp)
 je 1f
 std
1:
 call *48(%esp)
 pushfl
 popl %eax
 andl $1024,%eax
 cmpl 56(%esp),%eax
 jne 2f
 cmpl $0x12345678,%ebp
 jne 2f
 cmpl $0x23456789,%ebx
 jne 2f
 cmpl $0x34567890,%esi
 jne 2f
 cmpl $0x45678901,%edi
 jne 2f
 movl $1,%eax
 jmp 3f
2:
 xorl %eax,%eax
3:
 addl $24,%esp
 popl %edi
 popl %esi
 popl %ebx
 popl %ebp
 popfl
 ret
)");
// Snapshot selectors independently of the loop so ES restoration is checked.
static std::array<unsigned short, 4> segments() {
    std::array<unsigned short, 4> result;
    asm volatile("movw %%ds,%0; movw %%es,%1; movw %%fs,%2; movw %%gs,%3"
                 : "=m"(result[0]), "=m"(result[1]), "=m"(result[2]), "=m"(result[3]));
    return result;
}
#endif
// Every length and starting cell offset from zero through 132, with whole-array
// comparison checking guards as well as each converted cell. Random attributes
// include ignored flags and ACS, not just the editor's usual combinations.
static void loops() {
    unsigned char attributes[65536];
    for (auto& attribute : attributes) attribute = random_value() >> 24;
    std::array<chtype, 266> source{}, previous{}, ascii_source{}, cells_cpp{}, cells_other{};
    std::array<unsigned short, 266> packed_cpp{}, packed_other{}, memory_cpp{}, memory_other{};
    for (unsigned offset = 0; offset <= 132; ++offset) {
        for (unsigned count = 0; count <= 132; ++count) {
            for (unsigned column = 0; column < source.size(); ++column) {
                source[column] = random_value();
                previous[column] = (random_value() & 1) ? source[column] : random_value();
                ascii_source[column] = 32 + random_value() % 95;
            }
            if (count && (random_value() & 1)) ascii_source[1 + offset + random_value() % count] = random_value() & 31;
            packed_cpp.fill(0xface); packed_other = packed_cpp;
            cells_cpp.fill(0xdeadbeef); cells_other = cells_cpp;
            unsigned consumed = 0;
            do {
                const auto expected = compare_cpp(source.data() + offset + 1 + consumed,
                    previous.data() + offset + 1 + consumed, packed_cpp.data() + offset + 1 + consumed,
                    count - consumed, attributes, acs_map);
                const auto actual = compare(source.data() + offset + 1 + consumed,
                    previous.data() + offset + 1 + consumed, packed_other.data() + offset + 1 + consumed,
                    count - consumed, attributes, acs_map);
                require(expected == actual && packed_cpp == packed_other, "compare/convert guards or bounds");
                if (!expected) break;
                consumed += expected >> 16;
            } while (consumed < count);
            const chtype style = random_value() & A_ATTRIBUTES;
            const auto ascii_expected = ascii_cpp(ascii_source.data() + offset + 1, cells_cpp.data() + offset + 1, count, style, 4);
            require(ascii_expected == ascii(ascii_source.data() + offset + 1, cells_other.data() + offset + 1, count, style, 4)
                    && cells_cpp == cells_other, "ASCII prefix/guards");
            std::array<unsigned short, 266> narrow_source{};
            for (unsigned column = 0; column < narrow_source.size(); ++column)
                narrow_source[column] = ascii_source[column];
            cells_cpp.fill(0xdeadbeef); cells_other = cells_cpp;
            require(ascii_cpp(narrow_source.data() + offset + 1, cells_cpp.data() + offset + 1, count, style, 2) ==
                    ascii(narrow_source.data() + offset + 1, cells_other.data() + offset + 1, count, style, 2) &&
                    cells_cpp == cells_other, "16-bit ASCII prefix/guards");
            memory_cpp.fill(0xbeef); memory_other = memory_cpp;
            const unsigned same_expected = same_cpp(source.data() + offset + 1, previous.data() + offset + 1, count);
            require(same_expected == same(source.data() + offset + 1, previous.data() + offset + 1, count) &&
                    same(source.data() + offset + 1, source.data() + offset + 1, count) == 1, "same words");
            write_cpp(packed_cpp.data() + offset + 1, unsigned(memory_cpp.data() + offset + 1), count, _my_ds());
            write(packed_cpp.data() + offset + 1, unsigned(memory_other.data() + offset + 1), count, _my_ds());
            require(memory_cpp == memory_other, "writer guards");
#if EP_ASSEMBLY
            if (count == 0 || count == 1 || count == 132) {
                unsigned arguments[6] = {unsigned(source.data() + offset + 1), unsigned(previous.data() + offset + 1),
                    unsigned(packed_other.data() + offset + 1), count, unsigned(attributes), unsigned(acs_map)};
                unsigned same_arguments[6] = {arguments[0], arguments[1], count, 0, 0, 0};
                const auto saved_segments = segments();
                for (unsigned direction : {0u, 1024u}) {
                    require(ep_probe(reinterpret_cast<void*>(ep_dos_compare), arguments, direction), "compare ABI/DF");
                    unsigned ascii_arguments[6] = {unsigned(ascii_source.data() + offset + 1),
                        unsigned(cells_other.data() + offset + 1), count, style, 4, 0};
                    require(ep_probe(reinterpret_cast<void*>(ep_dos_ascii), ascii_arguments, direction), "ASCII ABI/DF");
                    ascii_arguments[0] = unsigned(narrow_source.data() + offset + 1);
                    ascii_arguments[4] = 2;
                    require(ep_probe(reinterpret_cast<void*>(ep_dos_ascii), ascii_arguments, direction), "16-bit ASCII ABI/DF");
                    unsigned write_arguments[6] = {unsigned(packed_other.data() + offset + 1),
                        unsigned(memory_other.data() + offset + 1), count, unsigned(_my_ds()), 0, 0};
                    require(ep_probe(reinterpret_cast<void*>(ep_dos_write), write_arguments, direction), "writer ABI/DF");
                    require(ep_probe(reinterpret_cast<void*>(ep_dos_same), same_arguments, direction), "same words ABI/DF");
                    require(saved_segments == segments(), "segment registers");
                }
            }
#endif
        }
    }
}
// Compare actual video words against a forced full PDCurses redraw after every
// batch. Alternate ordinary/fast refresh and exercise clear, endwin and staged
// virtual-screen work, so either implementation can safely follow the other.
static void screen() {
    std::array<unsigned short, 132 * 60> quick{}, full{};
    start_color();
    for (short pair = 1; pair < 32; ++pair) init_pair(pair, pair % 16, (pair / 2) % 16);
    PDC_set_blink(FALSE);
    wrefresh(stdscr);
    for (unsigned trial = 0; trial < 400; ++trial) {
        for (unsigned edit = 0; edit < 40; ++edit) {
            const int row = random_value() % LINES, column = random_value() % COLS;
            const chtype flags[] = {0, A_REVERSE, 0x00800000ul, A_BLINK, A_UNDERLINE, A_ALTCHARSET};
            mvaddrawch(row, column, (random_value() & 255) | COLOR_PAIR(1 + random_value() % 31) | flags[random_value() % 6]);
        }
        if (trial % 3 == 0) {
            // Move rows with changes pending on them, both ways, then change some more.
            const int top = random_value() % (LINES / 2), bottom = LINES / 2 + random_value() % (LINES / 2);
            const int distance = 1 + random_value() % 4;
            ep::ui::scroll_rows(top, bottom, trial % 2 ? distance : -distance);
            for (unsigned edit = 0; edit < 12; ++edit)
                mvaddrawch(random_value() % LINES, random_value() % COLS, (33 + random_value() % 90) | COLOR_PAIR(1 + random_value() % 31));
            if (trial % 9 == 0) wrefresh(stdscr); // PDCurses may take over at any moment.
        }
        if (trial % 13 == 0) {
            scrollok(stdscr, TRUE);
            wscrl(stdscr, trial % 2 ? 1 : -1);
            scrollok(stdscr, FALSE);
        }
        if (trial % 11 == 0) init_pair(3, random_value() % 16, random_value() % 16);
        if (trial % 17 == 0) clear();
        if (trial % 19 == 0) endwin();
        if (trial % 7 == 0) wnoutrefresh(stdscr);
        if (trial % 23 == 0) {
            curs_set(0);
            move((stdscr->_cury + 1) % LINES, (stdscr->_curx + 1) % COLS);
            require(refresh_screen() == OK, "hidden cursor refresh");
            curs_set(1);
        }
        require(refresh_screen() == OK, "fast refresh");
        require(_farpeekw(_dos_ds, 0x450) == unsigned((curscr->_cury << 8) | curscr->_curx), "BIOS cursor position");
        for (int row = 0; row < LINES; ++row) {
            require(stdscr->_firstch[row] == -1 && stdscr->_lastch[row] == -1 &&
                    curscr->_firstch[row] == -1 && curscr->_lastch[row] == -1, "clean change marks");
            require(std::memcmp(stdscr->_y[row], curscr->_y[row], COLS * sizeof(chtype)) == 0 &&
                    std::memcmp(stdscr->_y[row], SP->lastscr->_y[row], COLS * sizeof(chtype)) == 0, "curses screen images");
        }
        const unsigned address = (pdc_video_seg << 4) + pdc_video_ofs;
        dosmemget(address, LINES * COLS * 2, quick.data());
        wrefresh(curscr);
        dosmemget(address, LINES * COLS * 2, full.data());
        require(quick == full, "video differs from full PDCurses redraw");
        require(std::memcmp(stdscr->_y[0], SP->lastscr->_y[0], COLS * sizeof(chtype)) == 0, "last screen state");
    }
    // Pushback and nonblocking/timed paths themselves remain in wgetch.
    wint_t key = 0;
    nodelay(stdscr, TRUE); ungetch('z');
    require(get_wch(&key) == OK && key == 'z' && get_wch(&key) == ERR && stdscr->_nodelay, "pushback/nodelay");
    timeout(50); ungetch('t');
    require(get_wch(&key) == OK && key == 't' && stdscr->_delayms == 50, "timed pushback");
    timeout(-1); ungetch('b');
    require(get_wch(&key) == OK && key == 'b' && !stdscr->_nodelay, "blocking pushback/restored delay");
    ungetch(ALT_A);
    require(get_wch(&key) == OK && key == 27 && get_wch(&key) == OK && key == 'a', "native Alt pending letter");
}
// Choosing a colour scheme must repaint every cell, also those whose letter and colour pair
// stay the same. Draw the very same screen in one scheme after another, as browsing the list
// in the Colors box does, and compare it each time with a full redraw.
static void schemes() {
    std::array<unsigned short, 132 * 60> quick{}, full{};
    constexpr int scheme_count = 23;
    const unsigned address = (pdc_video_seg << 4) + pdc_video_ofs;
    int previous = -1;
    for (int step = 0; step < scheme_count * 4; ++step) {
        // First down the list, then up again, then by jumps.
        const int scheme = step < scheme_count ? step : step < scheme_count * 2 ? scheme_count * 2 - 1 - step
                                                                              : int(random_value() % scheme_count);
        ep::ui::init_theme(ep::color_scheme(static_cast<ep::ColorScheme>(scheme)));
        for (int row = 0; row < LINES; ++row)
            for (int column = 0; column < COLS; ++column)
                mvaddrawch(row, column, chtype('A' + column % 26) | COLOR_PAIR(1 + (row * 7 + column / 5) % 60));
        require(refresh_screen() == OK, "refresh after a scheme change");
        // A box opened on top defines its shadow's pairs only now, after the first refresh.
        init_pair(200, short(step % 16), short((step / 2 + 1) % 16));
        for (int column = 0; column < 20; ++column) mvaddrawch(5, column, chtype('s') | COLOR_PAIR(200));
        require(refresh_screen() == OK, "refresh after a new pair");
        dosmemget(address, LINES * COLS * 2, quick.data());
        wrefresh(curscr);
        dosmemget(address, LINES * COLS * 2, full.data());
        int stale = 0;
        for (int cell = 0; cell < LINES * COLS; ++cell) stale += quick[size_t(cell)] != full[size_t(cell)];
        if (stale) {
            endwin();
            std::printf("FAIL: %d of %d cells kept old colours, scheme %d after %d\n", stale, LINES * COLS, scheme, previous);
            std::exit(1);
        }
        previous = scheme;
    }
}
// Scrolling may move only the rows asked for. Work out here what every row must hold, with the
// cursor anywhere and right after PDCurses has drawn by itself, when the quick way is not open.
static void scrolling() {
    for (unsigned trial = 0; trial < 300; ++trial) {
        for (int row = 0; row < LINES; ++row)
            for (int column = 0; column < COLS; ++column) mvaddrawch(row, column, chtype('0' + (row + column + trial) % 60) | COLOR_PAIR(1 + row % 20));
        if (trial % 2) wrefresh(stdscr); else require(refresh_screen() == OK, "refresh before scrolling");
        std::vector<std::vector<chtype>> expected;
        for (int row = 0; row < LINES; ++row) expected.emplace_back(stdscr->_y[row], stdscr->_y[row] + COLS);
        const int top = random_value() % (LINES / 2), bottom = LINES / 2 + random_value() % (LINES / 2);
        const int count = (1 + random_value() % 3) * (random_value() & 1024 ? 1 : -1);
        const auto before = expected;
        for (int row = top; row <= bottom; ++row) {
            const int source = row + count;
            if (source >= top && source <= bottom) expected[size_t(row)] = before[size_t(source)];
            else expected[size_t(row)].assign(size_t(COLS), stdscr->_bkgd);
        }
        move(random_value() % LINES, random_value() % COLS);
        ep::ui::scroll_rows(top, bottom, count);
        for (int row = 0; row < LINES; ++row)
            require(std::equal(expected[size_t(row)].begin(), expected[size_t(row)].end(), stdscr->_y[row]), "scrolling moved a row it should not");
        require(refresh_screen() == OK, "refresh after scrolling");
    }
}
int main() {
    initscr(); cbreak(); noecho(); keypad(stdscr, TRUE);
    require(sizeof(chtype) == 4 && sizeof(char32_t) == 4, "32-bit cells and text required");
    require(COLS <= 132 && LINES <= 60, "test screen size");
    loops(); screen(); schemes(); scrolling(); endwin();
#if EP_ASSEMBLY
    std::puts("DOS screen tests passed (17,689 row intervals, guards, video redraws and ABI).");
#else
    std::puts("DOS screen C++ tests passed (17,689 row intervals, guards and video redraws; assembly disabled).");
#endif
}
