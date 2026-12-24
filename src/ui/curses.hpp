#pragma once
#include <cstdlib>
// Keep byte-only DOS curses compatibility entirely behind the screen layer.
#include <curses.h>
#include <cstdio>
#include <array>
#include <chrono>
#include <string_view>
#if defined(NCURSES_VERSION)
#include <csignal>
#include <termios.h>
#include <unistd.h>
#endif
#include "ui/mouse.hpp"
#include <cwchar>
#include <cwctype>
#include "core/codepage.hpp"
#if defined(__DJGPP__)
#include <time.h>
#include <dpmi.h>
#include <go32.h>
#include <sys/farptr.h>
namespace ep::ui {
// The mouse driver's pointer. It is hidden once when something is drawn, not around every
// write, since asking the driver takes a 386 milliseconds. It returns when the mouse is used.
struct DosPointer {
    bool captured = false;    // the program has the mouse
    bool hidden = false;      // by hide(); the driver counts, so each hide needs one show
    bool mouse_in_use = false; // the last input came from the mouse, not the keyboard
    int row = 0, column = 0;  // cell where it was hidden

    // Drawing under a visible pointer would leave a wrong character behind when it moves.
    void hide() {
        if (!captured || hidden) return;
        call(2);
        hidden = true;
        const auto place = call(3);
        row = place.x.dx >> 3;    // the driver counts eight steps to a cell
        column = place.x.cx >> 3;
    }
    void show() {
        if (!hidden) return;
        call(1);
        hidden = false;
    }
    // While waiting for input: typing keeps the pointer away until the mouse moves.
    void look_for_movement() {
        if (!captured || !hidden) return;
        const auto place = call(3);
        if (mouse_in_use || row != place.x.dx >> 3 || column != place.x.cx >> 3) show();
    }

private:
    // Interrupt 33h, the mouse driver: 1 shows the pointer, 2 hides it, 3 tells where it is.
    static __dpmi_regs call(unsigned short function) {
        __dpmi_regs registers{};
        registers.x.ax = function;
        __dpmi_int(0x33, &registers);
        return registers;
    }
};
inline DosPointer dos_pointer;
}
#include "dos_screen.hpp"

#undef getch
using cchar_t = chtype;
#ifndef CCHARW_MAX
#define CCHARW_MAX 2
#endif
// PDCurses shows bold as "colour number plus eight". That is brighter only among the
// standard colours, so a scheme with sixteen of its own switches bold off here and
// shows it by ink instead.
inline chtype dos_bold = A_BOLD;
#undef A_BOLD
#define A_BOLD dos_bold
inline void use_bright_bold(bool bright) { dos_bold = bright ? 0x00800000ul : 0; }
// Give the PC back as it was found: blinking text is on when a DOS program ends.
inline void restore_blinking() {
    __dpmi_regs registers{};
    registers.x.ax = 0x1003; // BIOS video: choose blinking or bright backgrounds.
    registers.x.bx = 1;      // Blinking.
    __dpmi_int(0x10, &registers);
}
// Characters 1-31 have pictures in video memory but not in the code page table.
inline unsigned char dos_screen_byte(char32_t character) {
    static const char32_t low[] = U"\0\u263a\u263b\u2665\u2666\u2663\u2660\u2022\u25d8\u25cb\u25d9\u2642\u2640\u266a\u266b\u263c\u25ba\u25c4\u2195\u203c\u00b6\u00a7\u25ac\u21a8\u2191\u2193\u2192\u2190\u221f\u2194\u25b2\u25bc";
    if (character >= 32 && character < 127) return static_cast<unsigned char>(character);
    // Rules and borders repeat one symbol many times: remember the last answer.
    static char32_t last_character = 0;
    static unsigned char last_byte = 0;
    if (character == last_character) return last_byte;
    const auto found = [&](unsigned char byte) { last_character = character; return last_byte = byte; };
    for (int index = 1; index < 32; ++index)
        if (low[index] == character) return found(static_cast<unsigned char>(index));
    if (character == U'\u25cf') return found(7);
    if (auto byte = ep::encode_char(character, 437)) return found(*byte);
    return found('?');
}
// Write Unicode through the core code page table on byte screens. The cells are
// made first and copied in one call: one call per character is slow on a 386.
inline int mvaddnwstr(int row, int column, const wchar_t* text, int count) {
    constexpr int widest_screen = 256;
    static chtype cells[widest_screen];
    if (move(row, column) == ERR) return ERR;
    const chtype attributes = getattrs(stdscr);
    const int limit = std::min({std::max(count, 0), COLS - column, widest_screen});
    int length = ep::ui::dos::ascii(text, cells, limit, attributes, sizeof(wchar_t));
    while (length < count && length < COLS - column && length < widest_screen && text[length]) {
        cells[length] = dos_screen_byte(text[length]) | attributes;
        ++length;
        length += ep::ui::dos::ascii(text + length, cells + length, limit - length, attributes, sizeof(wchar_t));
    }
    return length ? mvaddchnstr(row, column, cells, length) : OK;
}
namespace ep::ui {
// Put plain text (characters 32 to 126 only) on a row, with the attributes set last, for
// drawing the page. It goes straight into the row's cells: other calls copy it twice more.
inline void put_plain(int row, int column, const char32_t* text, int count) {
    count = std::min(count, COLS - column);
    if (row < 0 || row >= LINES || column < 0 || count <= 0) return;
    ep::ui::dos::ascii(text, stdscr->_y[row] + column, count, getattrs(stdscr), sizeof(char32_t));
    // Tell the next refresh which cells to look at.
    constexpr int nothing_changed = -1; // PDCurses calls it _NO_CHANGE.
    int& first = stdscr->_firstch[row];
    int& last = stdscr->_lastch[row];
    if (first == nothing_changed || column < first) first = column;
    last = std::max(last, column + count - 1);
}
}
// Read a cell for shadow restoration.
inline int mvin_wch(int row, int column, cchar_t* cell) {
    *cell = mvinch(row, column);
    return OK;
}
// Split a saved byte cell into its glyph and attributes.
inline int getcchar(const cchar_t* cell, wchar_t* text, attr_t* attributes, short* pair, void*) {
    text[0] = static_cast<wchar_t>(*cell & 0xff);
    text[1] = 0;
    *attributes = *cell & A_ATTRIBUTES & ~A_COLOR;
    *pair = PAIR_NUMBER(*cell);
    return OK;
}
// Restore an already encoded byte without translating it twice.
inline int setcchar(cchar_t* cell, const wchar_t* text, attr_t attributes, short pair, void*) {
    if (pair < 0 || pair > 255) return ERR;
    *cell = static_cast<unsigned char>(text[0]) | attributes | COLOR_PAIR(pair);
    return OK;
}
// Restore a saved cell with its own attributes.
inline int mvadd_wch(int row, int column, const cchar_t* cell) {
    attrset(A_NORMAL);
    return mvaddrawch(row, column, *cell);
}
// Normalize native DOS keys to the common screen key policy.
// Ctrl+I and Tab send the same byte. DOS shows whether Ctrl is held, so there it is a key of its own.
inline constexpr wint_t kCtrlIKey = KEY_F(62);
// Whether Alt has just been pressed and let go with no other key, which opens the menus. PDCurses can
// report that itself, but only while Num Lock and Caps Lock are off.
struct AltTap {
    bool held = false;  // Alt was down when last looked at.
    bool alone = false; // No other key has come since it went down.
    bool finished() {
        constexpr unsigned keyboard_flags = 0x417, alt_flag = 8;  // BIOS data area
        constexpr unsigned next_key = 0x41a, free_place = 0x41c;  // equal while no key is waiting
        const bool down = _farpeekb(_dos_ds, keyboard_flags) & alt_flag;
        if (down && !held) alone = true;
        const bool released = held && !down;
        held = down;
        // Alt with digits types a character on release, and that is waiting now.
        return released && alone && _farpeekw(_dos_ds, next_key) == _farpeekw(_dos_ds, free_place);
    }
};
inline AltTap alt_tap;
namespace ep::ui {
// A quick look for input while there is work to do. PDCurses puts seven questions to the mouse
// driver at each look, which would add about ten milliseconds to every letter on a 386. So most
// times only the PC's own key buffer is looked at, which is empty when its two ends meet. The
// driver counts clicks, so none is lost before the next full look.
inline bool nothing_waiting() {
    static int quick_looks = 0;
    constexpr int looks_between_full_ones = 8;
    const bool full_look = ++quick_looks >= looks_between_full_ones;
    if (full_look) quick_looks = 0;
    if (!dos_pointer.captured || full_look || !SP || SP->c_ungind) return false;
    constexpr unsigned first_key_waiting = 0x41a, end_of_waiting_keys = 0x41c; // BIOS data area
    return _farpeekw(_dos_ds, first_key_waiting) == _farpeekw(_dos_ds, end_of_waiting_keys);
}
}
inline int get_wch(wint_t* key) {
    static int pending = -1; // Second half of a native Alt shortcut.
    if (pending >= 0) {
        *key = pending;
        pending = -1;
        return OK;
    }
    int code;
    // getch.c refreshes before inspecting its pushback queue. Refresh here too,
    // then use its nonblocking path so filtering and ungetch keep their meaning.
    // Timed windows and halfdelay retain PDCurses' original timing policy.
    if (SP && stdscr && !stdscr->_nodelay && !stdscr->_delayms &&
        !SP->delaytenths && (SP->raw_inp || SP->cbreak)) {
        refresh();
        stdscr->_nodelay = TRUE;
        do {
            code = wgetch(stdscr);
            if (code == ERR && alt_tap.finished()) code = KEY_F(10);
            if (code == ERR) {
                ep::ui::dos_pointer.look_for_movement();
                __dpmi_yield();
            }
        } while (code == ERR);
        stdscr->_nodelay = FALSE;
    } else {
        code = stdscr && stdscr->_nodelay && ep::ui::nothing_waiting() ? ERR : wgetch(stdscr);
        if (code == ERR && alt_tap.finished()) code = KEY_F(10);
    }
    if (code == ERR) return ERR;
    ep::ui::dos_pointer.mouse_in_use = code == KEY_MOUSE;
    alt_tap.alone = false;
    if (code == 9 && (PDC_get_key_modifiers() & PDC_KEY_MODIFIER_CONTROL)) code = kCtrlIKey;
    if (code >= ALT_A && code <= ALT_Z) {
        pending = 'a' + code - ALT_A;
        *key = 27;
        return OK;
    }
    if (code == KEY_SUP) code = KEY_SR;
    if (code == KEY_SDOWN) code = KEY_SF;
    if (code == PADENTER) {
        *key = 13;
        return OK;
    }
    // Backspace and Ctrl+H both arrive as 8; only the held Ctrl key tells them apart.
    if (code == 8 && !(PDC_get_key_modifiers() & PDC_KEY_MODIFIER_CONTROL)) code = KEY_BACKSPACE;
    if (code >= 256) {
        *key = code;
        return KEY_CODE_YES;
    }
    *key = code < 128 ? code : ep::decode_byte(static_cast<unsigned char>(code), 437);
    return OK;
}
#endif

namespace ep::ui {
// Move screen rows top to bottom by `count` lines, up when positive, leaving blank ones.
inline void scroll_rows(int top, int bottom, int count) {
#if defined(__DJGPP__)
    if (dos::scroll_rows(top, bottom, count)) return;
#endif
    scrollok(stdscr, TRUE);
    // PDCurses refuses these limits, and would scroll the whole screen, unless the cursor is within them.
    move(top, 0);
    setscrreg(top, bottom);
    scrl(count);
    setscrreg(0, LINES - 1);
    scrollok(stdscr, FALSE);
}
// Wait for a key for so many milliseconds, or without end when negative. PDCurses on DOS looks
// for keys, and at the time, too seldom for a moving picture, so there we look all the time.
inline int wait_for_key(wint_t* key, int milliseconds) {
#if defined(__DJGPP__)
    if (milliseconds >= 0) {
        const uclock_t started = uclock();
        const uclock_t enough = static_cast<uclock_t>(milliseconds) * UCLOCKS_PER_SEC / 1000;
        nodelay(stdscr, TRUE);
        int status = ERR;
        while ((status = get_wch(key)) == ERR && uclock() - started < enough) __dpmi_yield();
        nodelay(stdscr, FALSE);
        return status;
    }
#endif
    timeout(milliseconds);
    return get_wch(key);
}
// DOS shortcuts are ASCII; other screens retain locale-aware case conversion.
inline wint_t shortcut_lower(wint_t character) {
#if defined(__DJGPP__)
    return character >= 'A' && character <= 'Z' ? character + ('a' - 'A') : character;
#else
    return std::towlower(character);
#endif
}
#if !defined(__DJGPP__)
// Put plain text (characters 32 to 126 only) on a row, with the attributes set last.
inline void put_plain(int row, int column, const char32_t* text, int count) {
    constexpr int longest = 128;
    wchar_t cells[longest];
    for (int written = 0; written < count;) {
        const int part = std::min(longest, count - written);
        for (int cell = 0; cell < part; ++cell) cells[cell] = static_cast<wchar_t>(text[written + cell]);
        mvaddnwstr(row, column + written, cells, part);
        written += part;
    }
}
#endif
// Ask DOS for some working memory now, while a document is opening. Otherwise the first
// letters typed have to wait for it, a page at a time.
inline void warm_memory() {
#if defined(__DJGPP__)
    constexpr size_t working_memory = 192 * 1024, page = 4096;
    if (auto* memory = static_cast<volatile char*>(std::malloc(working_memory))) {
        for (size_t place = 0; place < working_memory; place += page) memory[place] = 0;
        std::free(const_cast<char*>(memory));
    }
#endif
}
// Capitalize ASCII labels on DOS without adding missing functions to std.
inline wint_t shortcut_upper(wint_t character) {
#if defined(__DJGPP__)
    return character >= 'a' && character <= 'z' ? character - ('a' - 'A') : character;
#else
    return std::towupper(character);
#endif
}
// Only letters participate in native DOS dialog shortcuts.
inline bool shortcut_alpha(wint_t character) {
#if defined(__DJGPP__)
    const auto lower = shortcut_lower(character);
    return lower >= 'a' && lower <= 'z';
#else
    return std::iswalpha(character);
#endif
}
}

namespace ep::ui {
inline std::optional<MouseEvent> terminal_mouse_release; // Native DOS can combine a quick press and release.
inline int terminal_mouse_button = 0; // ncurses movement reports may omit button state.
// ncurses enables its terminfo mouse mode, which may be 1000 or 1003. Override
// that with xterm button-event tracking (1002), SGR cells (1006), never hover.
// References: ncurses curs_mouse(3X), PORTABILITY; xterm ctlseqs, DECSET 1002/1006.
inline void terminal_mouse_enable(bool enabled) {
    terminal_mouse_button = 0;
    terminal_mouse_release.reset();
    mouseinterval(0);
#if defined(PDCURSES)
#if defined(__DJGPP__)
    dos_pointer.show(); // PDCurses counts on showing and hiding it in turn
#endif
    const int result = mouse_set(enabled ? BUTTON1_PRESSED | BUTTON1_RELEASED | BUTTON1_MOVED |
        BUTTON2_PRESSED | BUTTON2_RELEASED | BUTTON3_PRESSED | BUTTON3_RELEASED |
        MOUSE_WHEEL_SCROLL | BUTTON_MODIFIER_SHIFT : 0);
#if defined(__DJGPP__)
    dos_pointer.captured = enabled && result == OK;
#else
    (void)result;
#endif
#else
    mousemask(enabled ? ALL_MOUSE_EVENTS | REPORT_MOUSE_POSITION : 0, nullptr);
    // Ask for the newer reports (1006) only where curses reads them. For tmux and screen it
    // expects the older kind, and would pass the newer ones on as typed text.
    const char* report_start = tigetstr("kmous");
    const bool newer_reports = report_start && report_start != reinterpret_cast<char*>(-1) &&
        std::string_view(report_start) == "\033[<";
    std::fputs(!enabled ? "\033[?1003l\033[?1002l\033[?1000l\033[?1006l" :
        newer_reports ? "\033[?1003l\033[?1002h\033[?1006h" : "\033[?1003l\033[?1006l\033[?1002h", stdout);
    std::fflush(stdout);
#endif
}
// Use elapsed wall time, never CPU time, to pair presses without delaying input.
inline uint64_t terminal_mouse_milliseconds() {
#if defined(__DJGPP__)
    return static_cast<uint64_t>(uclock()) * 1000 / UCLOCKS_PER_SEC;
#else
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
#endif
}
#if !defined(PDCURSES)
// Decode one ncurses state without reading input; fixtures exercise the same adapter.
inline std::optional<MouseEvent> decode_terminal_mouse(const MEVENT& native) {
    MouseEvent event;
    event.row = native.y;
    event.column = native.x;
    event.shift = (native.bstate & BUTTON_SHIFT) != 0;
    if (native.bstate & REPORT_MOUSE_POSITION) {
        if (!terminal_mouse_button) return {};
        event.button = terminal_mouse_button;
        event.kind = MouseKind::Move;
        return event;
    }
    if (native.bstate & BUTTON4_PRESSED) event.kind = MouseKind::WheelUp;
    else if (native.bstate & BUTTON5_PRESSED) event.kind = MouseKind::WheelDown;
    else {
        const mmask_t presses[] = {BUTTON1_PRESSED, BUTTON2_PRESSED, BUTTON3_PRESSED};
        const mmask_t releases[] = {BUTTON1_RELEASED, BUTTON2_RELEASED, BUTTON3_RELEASED};
        for (int button = 0; button < 3; ++button) {
            if (!(native.bstate & (presses[button] | releases[button]))) continue;
            event.button = button + 1;
            event.kind = native.bstate & presses[button] ? MouseKind::Press : MouseKind::Release;
            terminal_mouse_button = event.kind == MouseKind::Press ? event.button : 0;
            return event;
        }
        return {};
    }
    return event;
}
#endif
// Decode library events here only; no platform bit masks escape the adapter.
inline std::optional<MouseEvent> terminal_mouse_event() {
    MouseEvent event;
#if defined(PDCURSES)
    if (terminal_mouse_release) {
        const auto released = *terminal_mouse_release;
        terminal_mouse_release.reset();
        return released;
    }
    request_mouse_pos();
    event.row = Mouse_status.y;
    event.column = Mouse_status.x;
    if (MOUSE_WHEEL_UP) event.kind = MouseKind::WheelUp;
    else if (MOUSE_WHEEL_DOWN) event.kind = MouseKind::WheelDown;
    else {
        for (int button = 0; button < 3; ++button) {
            if (!(Mouse_status.changes & (1 << button))) continue;
            event.button = button + 1;
            event.shift = (Mouse_status.button[button] & PDC_BUTTON_SHIFT) != 0;
            const int action = Mouse_status.button[button] & BUTTON_ACTION_MASK;
            if (action == BUTTON_CLICKED || action == BUTTON_DOUBLE_CLICKED || action == BUTTON_TRIPLE_CLICKED) {
                // dos/pdckbd.c can combine hardware press/release counts even with interval zero.
                event.kind = MouseKind::Release;
                terminal_mouse_release = event;
                ungetch(KEY_MOUSE);
                event.kind = MouseKind::Press;
                return event;
            }
            event.kind = action == BUTTON_PRESSED ? MouseKind::Press :
                action == BUTTON_RELEASED ? MouseKind::Release : MouseKind::Move;
            return event;
        }
        return {};
    }
#else
    MEVENT native{};
    if (getmouse(&native) != OK) return {};
    return decode_terminal_mouse(native);
#endif
    return event;
}
}

namespace ep::ui {
#if defined(NCURSES_VERSION)
inline termios mouse_exit_terminal{}; // Original line discipline, saved before curses changes it.
inline bool mouse_exit_terminal_saved = false; // Never restore an uninitialized terminal record.
// Async-signal-safe cleanup also works when a signal interrupts a modal input wait.
inline void mouse_termination_signal(int signal_number) {
    constexpr char release[] = "\033[?1003l\033[?1002l\033[?1000l\033[?1006l\033[0m\033[?25h\033[?1049l";
    const auto written = ::write(STDOUT_FILENO, release, sizeof(release)-1);
    (void)written;
    if (mouse_exit_terminal_saved) tcsetattr(STDIN_FILENO, TCSANOW, &mouse_exit_terminal);
    _exit(128+signal_number);
}
#endif
// Restore terminal ownership on return and exceptions; signals use the safe path above.
class MouseTerminalExit {
public:
    // Save before initscr/raw, including for errors during initialization.
    MouseTerminalExit() {
#if defined(NCURSES_VERSION)
        mouse_exit_terminal_saved = tcgetattr(STDIN_FILENO,&mouse_exit_terminal) == 0;
        for (size_t index=0;index<signals_.size();++index) {
            struct sigaction action{};
            action.sa_handler = mouse_termination_signal;
            sigemptyset(&action.sa_mask);
            sigaction(signals_[index],&action,&previous_[index]);
        }
#endif
    }
    // A partially initialized screen may still need to return terminal modes.
    ~MouseTerminalExit() {
        if (stdscr && !isendwin()) { terminal_mouse_enable(false); endwin(); }
#if defined(NCURSES_VERSION)
        for (size_t index=0;index<signals_.size();++index) sigaction(signals_[index],&previous_[index],nullptr);
#endif
    }
private:
#if defined(NCURSES_VERSION)
    std::array<int,4> signals_{{SIGTERM,SIGHUP,SIGINT,SIGQUIT}}; // Catchable termination signals restore mouse modes.
    std::array<struct sigaction,4> previous_{}; // Embedded users regain their original handlers.
#endif
};
}

namespace ep::ui {
// After a mouse change only, take a bounded burst of waiting reports before repainting.
// Keys are put back unchanged; the ordinary typing path never calls this helper.
inline bool mouse_input_waiting() {
    static int taken = 0; // Bound floods so a held pointer still shows progress.
    if (++taken >= 16) { taken = 0; return false; }
    nodelay(stdscr, TRUE);
    wint_t key = 0;
    const int status = get_wch(&key);
    nodelay(stdscr, FALSE);
    if (status != ERR) {
#if defined(__DJGPP__)
        ungetch(status == KEY_CODE_YES || key < 128 ? static_cast<int>(key) :
            static_cast<int>(ep::encode_char(static_cast<char32_t>(key),437).value_or('?')));
#else
        if (status == KEY_CODE_YES) ungetch(static_cast<int>(key));
        else unget_wch(key);
#endif
    }
    if (status == KEY_CODE_YES && key == KEY_MOUSE) return true;
    taken = 0;
    return false;
}
}
