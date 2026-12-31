/* The main thread owns editable cells and all memory.h allocations. The window
   thread owns Windows objects and paints text row snapshots without holding the lock.
   While a preview picture is present, painting holds the lock through picture and
   text overlays, so only the main thread may replace or free its memory.
   The lock protects shown cells, pictures, palette, dimensions and the input ring. Events
   and posted messages cross threads. Only a copied text is handed over with a
   synchronous message; the main thread holds no lock then, and the window thread
   never waits for it without a limit. */
#define _WIN32_WINNT 0x0601
#include <windows.h>
#undef COLOR_MENU
#include <string.h>
#include <wchar.h>
#include "screen.h"
#include "mouse.h"
#include "properties.h"
#include "memory.h"
#include "codepage.h"
#include "utf8.h"
#include "line_shapes.h"

/* Cells retain palette indices so a palette change also changes old text. */
enum { MOST_COLUMNS = 4096 };
typedef struct {
    uint32_t letter; /* Unicode scalar, independent of the document encoding. */
    Colors colors; /* Resolved color indices and original style bits. */
    unsigned char shade; /* Percentage towards the page ink; zero is plain. */
} Cell;
static CRITICAL_SECTION guard;
static HANDLE window_thread, ready_event, key_event, ending_event;
static HWND window_handle;
static Cell *editable, *shown;
/* The padded picture is immutable until the main thread replaces it under guard. */
typedef struct {
    BITMAPINFOHEADER header; /* A negative height keeps preview strips in top-down order. */
    RGBQUAD colors[256]; /* DIB colors are BGR bytes, unlike COLORREF's numeric order. */
} PictureInfo;
static PictureInfo picture_info;
static uint8_t *picture_dots; /* Only the main thread allocates and frees; painters hold guard. */
static int picture_reopening; /* A delivered resize permits one close to retain the old picture. */
static int cells_changed; /* Dot sizes can change even when row and column counts do not. */
static int rows, columns, wanted_rows, wanted_columns, resized;
static int cell_width, cell_height = 20, cursor_row = -1, cursor_column;
static int next_cursor_row = -1, next_cursor_column; /* The main thread's, until screen_show(). */
static int gave_close; /* 1 if the last key was an Escape made by closing the window. */
static int close_mark, close_escapes, initialized, opening_ok;
/* Keep reports together until the main thread can publish them to the editor. */
typedef struct {
    uint32_t key; /* Ordinary keys and mouse reports share their arrival order. */
    MouseEvent report; /* Only KEY_MOUSE uses this private copy. */
    uint32_t milliseconds; /* Click pairing must use arrival time, not drawing time. */
} InputEvent;
static InputEvent keys[256];
static unsigned key_head, key_tail;
static int mouse_is_used; /* Protected by guard because the main thread changes it. */
static MouseEvent held_mouse; /* Only the window thread owns the active drag. */
static int wheel_remainder, alt_tap;
/* Character messages carry scan codes, so overlapping keys need separate origins. */
enum { CHARACTER_CONTROL_H = 1, CHARACTER_SHIFT_TAB = 2, CHARACTER_ALT = 4 };
static unsigned char character_origin[512];
static COLORREF palette[16];
static Colors page_colors;
static HFONT fonts[4];
/* EP Mono hasn't got the arrows, triangles and circles of the screen. These fonts are part of Windows; the first two are as wide as a cell. */
enum { SYMBOL_FONTS = 3 };
static HFONT symbol_fonts[SYMBOL_FONTS];
static wchar_t font_paths[4][MAX_PATH];
static int fonts_added[4];
static int focused, caret_exists;
static HANDLE copied_text;   /* The main thread's, while it fills it for the clipboard. */
static DWORD copied_number;  /* The clipboard's count of changes just before the last copying here, */
static int was_given;        /* and whether Windows took that text. */
static unsigned char covered[8192]; /* A bit for each 16-bit letter that the page's font has. */
enum { MESSAGE_SHOW = WM_APP + 1, MESSAGE_CURSOR, MESSAGE_STOP, MESSAGE_MOUSE, MESSAGE_FIT, MESSAGE_GIVE };

/* ---- The size of the letters ----
   Heights are dots of the monitor. More height of the window gives more rows. More width gives more columns until the paper fits,
   and then larger letters. Only the window's thread decides; `guard` protects cell_width and cell_height, which both threads read. */
enum { USUAL_DPI = 96, USUAL_HEIGHT = 20, SMALLEST_HEIGHT = 10, LARGEST_HEIGHT = 200, FEWEST_COLUMNS = 80, FEWEST_ROWS = 25 };
enum { START_COLUMNS = 88, START_ROWS = 36, MEASURED_EM = 1000 };
static int monitor_dpi = USUAL_DPI; /* What Windows' scaling makes of 96 dots an inch. */
static int height_by_hand;          /* What the user chose with Ctrl+wheel, or 0. */
static int letter_percent;          /* The same in percent of usual_height(), as ep.ini keeps it. Protected by guard while the window is open. */
static int paper_columns;           /* What the whole paper needs, or 0 until the program has said it. Protected by guard. */
static int font_height, font_advance; /* Of the page's font with an em of MEASURED_EM dots. */
static const wchar_t *page_family;
/* These came with Windows 10, so they are looked up: without them EP still starts, only less sharp. */
typedef BOOL (WINAPI *SetAwareness)(HANDLE);
typedef UINT (WINAPI *DpiForWindow)(HWND);
typedef BOOL (WINAPI *AdjustForDpi)(RECT *, DWORD, BOOL, DWORD, UINT);
static DpiForWindow dpi_for_window;
static AdjustForDpi adjust_for_dpi;
static void change_height_by_hand(HWND window, int is_larger);

/* Blend channels with integers to keep every platform free of floating point. */
static COLORREF mixture(COLORREF first, COLORREF second, int percent)
{
    return RGB((GetRValue(first)*(100-percent)+GetRValue(second)*percent)/100,
               (GetGValue(first)*(100-percent)+GetGValue(second)*percent)/100,
               (GetBValue(first)*(100-percent)+GetBValue(second)*percent)/100);
}
/* Match Linux's inherited color decisions without losing real font styles. */
static Colors real_colors(Colors colors)
{
    unsigned look = colors >> LOOK_SHIFT;
    Colors plain = colors & 255, page = color_for(COLOR_PAGE);
    if ((plain == color_for(COLOR_BOLD) && (color_inherited & 1)) ||
        (plain == color_for(COLOR_UNDERLINE) && (color_inherited & 2))) {
        if (look & (LOOK_BOLD | LOOK_UNDERLINE)) plain = page;
    } else if (look && ((plain == color_reversed(color_for(COLOR_BOLD)) && (color_inherited & 1)) ||
                       (plain == color_reversed(color_for(COLOR_UNDERLINE)) && (color_inherited & 2))))
        plain = color_reversed(page);
    if (!color_attributes) look &= ~(LOOK_HIDDEN | LOOK_RAISED_OR_SMALL);
    return (Colors)(plain | (look << LOOK_SHIFT));
}
/* Wake a sleeping reader only after the ring has a complete key. */
static void enqueue(uint32_t key)
{
    EnterCriticalSection(&guard);
    /* The final usable entry belongs to the release of an accepted press. */
    if ((key_head + 1) % 256 != key_tail && (key_head + 2) % 256 != key_tail) {
        keys[key_head].key = key;
        key_head = (key_head + 1) % 256;
    }
    SetEvent(key_event);
    LeaveCriticalSection(&guard);
}
/* Clamp before division so dragging above or left of the window stays in bounds. */
static void mouse_cell(MouseEvent *report, int horizontal, int vertical)
{
    EnterCriticalSection(&guard);
    report->row = vertical < 0 ? 0 : vertical / cell_height;
    report->column = horizontal < 0 ? 0 : horizontal / cell_width;
    if (report->row >= rows) report->row = rows > 0 ? rows - 1 : 0;
    if (report->column >= columns) report->column = columns > 0 ? columns - 1 : 0;
    LeaveCriticalSection(&guard);
}
/* Replace only the newest pending move, preserving keys and button transitions. */
static int enqueue_mouse(const MouseEvent *report)
{
    unsigned destination;
    int accepted = 0;
    EnterCriticalSection(&guard);
    destination = (key_head + 255) % 256;
    if (report->kind == MOUSE_MOVE && key_head != key_tail &&
        keys[destination].key == KEY_MOUSE && keys[destination].report.kind == MOUSE_MOVE) {
        accepted = 1;
    } else if ((key_head + 1) % 256 != key_tail &&
               (report->kind == MOUSE_RELEASE || (key_head + 2) % 256 != key_tail)) {
        destination = key_head;
        key_head = (key_head + 1) % 256;
        accepted = 1;
    }
    if (accepted) {
        keys[destination].key = KEY_MOUSE;
        keys[destination].report = *report;
        keys[destination].milliseconds = (uint32_t)GetMessageTime();
        SetEvent(key_event);
    }
    LeaveCriticalSection(&guard);
    return accepted;
}
/* Clear ownership before ReleaseCapture, which can call us back immediately. */
static void release_mouse(HWND window)
{
    if (held_mouse.button) {
        MouseEvent report = held_mouse;
        held_mouse.button = 0;
        report.kind = MOUSE_RELEASE;
        report.shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        enqueue_mouse(&report);
    }
    if (GetCapture() == window) ReleaseCapture();
}
/* Ignore extra buttons while a drag owns capture, and omit moves within a cell. */
static void take_mouse(HWND window, UINT message, WPARAM word, LPARAM parameter)
{
    MouseEvent report;
    int enabled, button = 0;
    if (message != WM_MOUSEMOVE) alt_tap = 0;
    EnterCriticalSection(&guard);
    enabled = mouse_is_used;
    LeaveCriticalSection(&guard);
    if (!enabled) {
        release_mouse(window);
        wheel_remainder = 0;
        return;
    }
    memset(&report, 0, sizeof report);
    report.shift = (word & MK_SHIFT) != 0;
    if (message == WM_MOUSEWHEEL) {
        POINT place;
        int distance = (short)HIWORD(word);
        place.x = (short)LOWORD(parameter);
        place.y = (short)HIWORD(parameter);
        if (!ScreenToClient(window, &place)) return;
        mouse_cell(&report, place.x, place.y);
        if ((distance < 0 && wheel_remainder > 0) || (distance > 0 && wheel_remainder < 0)) wheel_remainder = 0;
        wheel_remainder += distance;
        while (wheel_remainder >= WHEEL_DELTA || wheel_remainder <= -WHEEL_DELTA) {
            report.kind = wheel_remainder > 0 ? MOUSE_WHEEL_UP : MOUSE_WHEEL_DOWN;
            if (word & MK_CONTROL) change_height_by_hand(window, wheel_remainder > 0);
            else enqueue_mouse(&report);
            wheel_remainder += wheel_remainder > 0 ? -WHEEL_DELTA : WHEEL_DELTA;
        }
        return;
    }
    mouse_cell(&report, (short)LOWORD(parameter), (short)HIWORD(parameter));
    if (message == WM_MOUSEMOVE) {
        if (!held_mouse.button || (report.row == held_mouse.row && report.column == held_mouse.column)) return;
        report.button = held_mouse.button;
        report.kind = MOUSE_MOVE;
        held_mouse = report;
        enqueue_mouse(&report);
        return;
    }
    if (message == WM_LBUTTONDOWN || message == WM_LBUTTONUP) button = 1;
    else if (message == WM_MBUTTONDOWN || message == WM_MBUTTONUP) button = 2;
    else if (message == WM_RBUTTONDOWN || message == WM_RBUTTONUP) button = 3;
    if (message == WM_LBUTTONUP || message == WM_MBUTTONUP || message == WM_RBUTTONUP) {
        if (held_mouse.button == button) {
            held_mouse = report;
            held_mouse.button = button;
            release_mouse(window);
        }
        return;
    }
    if (held_mouse.button) return;
    report.button = button;
    report.kind = MOUSE_PRESS;
    if (enqueue_mouse(&report)) {
        held_mouse = report;
        SetCapture(window);
        if (GetCapture() != window) release_mouse(window);
    }
}
/* A persistent Escape lets nested boxes unwind before the editor asks to quit. */
static void request_close(void)
{
    EnterCriticalSection(&guard);
    close_mark = 1;
    close_escapes = 0;
    SetEvent(key_event);
    LeaveCriticalSection(&guard);
}
/* The window thread alone manages the focus-owned native caret. */
static void update_caret(void)
{
    int row, column, visible;
    EnterCriticalSection(&guard);
    row = cursor_row;
    column = cursor_column;
    visible = focused && row >= 0 && row < wanted_rows && column >= 0 && column < wanted_columns;
    LeaveCriticalSection(&guard);
    if (caret_exists) {
        DestroyCaret();
        caret_exists = 0;
    }
    if (visible && CreateCaret(window_handle, NULL, cell_width, cell_height / 8)) {
        caret_exists = 1;
        SetCaretPos(column * cell_width, (row + 1) * cell_height - cell_height / 8);
        ShowCaret(window_handle);
    }
}
/* Fill rectangles with DC brushes rather than allocating one brush per cell. */
static void fill_rectangle(HDC dc, const RECT *area, COLORREF color)
{
    SetDCBrushColor(dc, color);
    FillRect(dc, area, (HBRUSH)GetStockObject(DC_BRUSH));
}
/* Encode a scalar for GDI, including supplementary letters. */
static int wide_letter(uint32_t letter, WCHAR text[2])
{
    if (letter > 0x10ffff || (letter >= 0xd800 && letter <= 0xdfff)) letter = '?';
    if (letter < 0x10000) {
        text[0] = (WCHAR)letter;
        return 1;
    }
    letter -= 0x10000;
    text[0] = (WCHAR)(0xd800 + (letter >> 10));
    text[1] = (WCHAR)(0xdc00 + (letter & 1023));
    return 2;
}
/* Check coverage before asking Windows to substitute a missing letter. */
static int has_letter(HDC dc, const WCHAR *text, int length)
{
    WORD glyphs[2];
    if (GetGlyphIndicesW(dc, text, length, glyphs, GGI_MARK_NONEXISTING_GLYPHS) == GDI_ERROR) return 0;
    return glyphs[0] != 0xffff && (length == 1 || glyphs[1] != 0xffff);
}
/* Notes the letters of the page's font once, because asking Windows for each drawn letter is slow. */
static void note_coverage(HDC dc)
{
    const DWORD size = GetFontUnicodeRanges(dc, NULL);
    GLYPHSET *set = size ? (GLYPHSET *)HeapAlloc(GetProcessHeap(), 0, size) : NULL; /* memory.h is the main thread's. */
    DWORD range;
    memset(covered, 0, sizeof covered);
    if (set && GetFontUnicodeRanges(dc, set)) {
        for (range = 0; range < set->cRanges; ++range) {
            unsigned letter = set->ranges[range].wcLow, count = set->ranges[range].cGlyphs;
            for (; count && letter < 65536; --count, ++letter) covered[letter / 8] |= (unsigned char)(1 << letter % 8);
        }
    }
    if (set) HeapFree(GetProcessHeap(), 0, set);
}
/* 1 if a letter is drawn with the page's font, together with its neighbours. */
static int is_ordinary(uint32_t letter)
{
    return letter < 65536 && covered[letter / 8] >> letter % 8 & 1 && (letter < 0x2500 || letter > 0x259F);
}
/* Takes a function of Windows that older versions haven't got. */
static void find_function(const char *name, void *function, size_t size)
{
    FARPROC found = GetProcAddress(GetModuleHandleW(L"user32.dll"), name);
    memcpy(function, &found, size);
}
/* Asks Windows for the monitor's real dots. Else it would stretch a small picture of the window, and the letters would be blurry. */
static void use_real_dots(void)
{
    SetAwareness set_awareness;
    find_function("SetProcessDpiAwarenessContext", &set_awareness, sizeof set_awareness);
    find_function("GetDpiForWindow", &dpi_for_window, sizeof dpi_for_window);
    find_function("AdjustWindowRectExForDpi", &adjust_for_dpi, sizeof adjust_for_dpi);
    /* -4 stands for each monitor's own scaling, frame and title included. */
    if (!set_awareness || !set_awareness((HANDLE)(LONG_PTR)-4)) SetProcessDPIAware();
}
/* The size of the whole window around an inside of this size. */
static SIZE with_frame(int width, int height)
{
    RECT area = {0, 0, width, height};
    SIZE size;
    if (!adjust_for_dpi || !adjust_for_dpi(&area, WS_OVERLAPPEDWINDOW, FALSE, 0, (UINT)monitor_dpi)) AdjustWindowRect(&area, WS_OVERLAPPEDWINDOW, FALSE);
    size.cx = area.right - area.left;
    size.cy = area.bottom - area.top;
    return size;
}
/* The size of the font whose letters fill cells of this height. */
static int em_for_height(int height) { return (height * MEASURED_EM + font_height / 2) / font_height; }
/* How wide the cells of this height are. */
static int width_for_height(int height)
{
    const int width = (em_for_height(height) * font_advance + MEASURED_EM / 2) / MEASURED_EM;
    return width > 0 ? width : 1;
}
/* The height that suits the monitor. */
static int usual_height(void) { return USUAL_HEIGHT * monitor_dpi / USUAL_DPI; }
/* The height that the user's wish means on this monitor, or 0 for none. */
static int wished_height(void)
{
    int height = (usual_height() * letter_percent + 50) / 100;
    if (!letter_percent) return 0;
    if (height < SMALLEST_HEIGHT) height = SMALLEST_HEIGHT;
    if (height > LARGEST_HEIGHT) height = LARGEST_HEIGHT;
    return height;
}
/* 1 if cells of this height leave room for so many columns and the fewest rows. */
static int has_room(int height, int columns_needed, int width, int room)
{
    return width_for_height(height) * columns_needed <= width && height * FEWEST_ROWS <= room;
}
/* The height of the cells in a window whose inside has this size. */
static int choose_height(int width, int room)
{
    int height = height_by_hand ? height_by_hand : usual_height(), needed;
    EnterCriticalSection(&guard);
    needed = paper_columns;
    LeaveCriticalSection(&guard);
    if (!height_by_hand && needed) {
        int larger = height + 1;
        /* Cells that are only higher, but not wider, would cost rows for nothing. */
        for (; larger <= LARGEST_HEIGHT && has_room(larger, needed, width, room); ++larger)
            if (width_for_height(larger) > width_for_height(height)) height = larger;
        /* A page wider than usual gets smaller letters if it fits then and they can still be read. Otherwise it moves sideways. */
        if (needed > START_COLUMNS) {
            int smaller = height;
            while (width_for_height(smaller) * needed > width && (smaller - 1) * 10 >= usual_height() * 7) --smaller;
            if (width_for_height(smaller) * needed <= width) height = smaller;
        }
    }
    while (height > SMALLEST_HEIGHT && !has_room(height, FEWEST_COLUMNS, width, room)) --height;
    return height;
}
/* One font of this size. */
static HFONT make_font(int em, int variant, const wchar_t *family)
{
    return CreateFontW(-em, 0, 0, 0, variant & 1 ? FW_BOLD : FW_NORMAL, (variant & 2) != 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, family);
}
/* Makes all fonts for cells of this height, and changes the cells to it. If Windows can't, everything stays and it returns 0. */
static int use_height(int height)
{
    static const wchar_t *const symbol_names[SYMBOL_FONTS] = {L"Courier New", L"Consolas", L"Segoe UI Symbol"};
    const int em = em_for_height(height);
    HFONT made[4 + SYMBOL_FONTS];
    int number, is_complete = 1;
    for (number = 0; number < 4 + SYMBOL_FONTS; ++number) {
        made[number] = number < 4 ? make_font(em, number, page_family) : make_font(em, 0, symbol_names[number - 4]);
        if (!made[number]) is_complete = 0;
    }
    for (number = 0; number < 4 + SYMBOL_FONTS; ++number) {
        HFONT *const used = number < 4 ? &fonts[number] : &symbol_fonts[number - 4];
        HFONT unwanted = made[number];
        if (is_complete) {
            unwanted = *used;
            *used = made[number];
        }
        if (unwanted) DeleteObject(unwanted);
    }
    if (!is_complete) return 0;
    EnterCriticalSection(&guard);
    if (cell_height != height || cell_width != width_for_height(height)) cells_changed = 1;
    cell_height = height;
    cell_width = width_for_height(height);
    LeaveCriticalSection(&guard);
    return 1;
}
/* Fits letters, rows and columns to the window, after its size, the monitor, the paper or the user's wish changed. */
static void fit_window(HWND window)
{
    RECT inside;
    int height;
    if (IsIconic(window) || !GetClientRect(window, &inside)) return;
    height = choose_height(inside.right, inside.bottom);
    if (height != cell_height && use_height(height)) {
        InvalidateRect(window, NULL, FALSE);
        update_caret();
    }
    EnterCriticalSection(&guard);
    wanted_columns = inside.right / cell_width;
    wanted_rows = inside.bottom / cell_height;
    if (wanted_columns > MOST_COLUMNS) wanted_columns = MOST_COLUMNS;
    if (wanted_columns < 1) wanted_columns = 1;
    if (wanted_rows < 1) wanted_rows = 1;
    resized = 1;
    SetEvent(key_event);
    LeaveCriticalSection(&guard);
}
/* Makes the letters larger or smaller by a tenth, as far as the window has room for 80 by 25. The wheel stops at the size that
   EP would choose itself, and there the size is automatic again: otherwise nobody could go back to that. */
static void change_height_by_hand(HWND window, int is_larger)
{
    const int step = cell_height / 10 > 1 ? cell_height / 10 : 1;
    int height = cell_height + (is_larger ? step : -step);
    RECT inside;
    int automatic, percent = 0;
    if (!GetClientRect(window, &inside)) return;
    height_by_hand = 0;
    automatic = choose_height(inside.right, inside.bottom);
    if (height < SMALLEST_HEIGHT) height = SMALLEST_HEIGHT;
    if (height > LARGEST_HEIGHT) height = LARGEST_HEIGHT;
    if (is_larger ? cell_height >= automatic || height < automatic : cell_height <= automatic || height > automatic) {
        height_by_hand = height;
        height_by_hand = choose_height(inside.right, inside.bottom);
        if (height_by_hand == automatic) height_by_hand = 0; /* The window allows nothing else. */
        percent = (height_by_hand * 100 + usual_height() / 2) / usual_height();
    }
    EnterCriticalSection(&guard);
    letter_percent = percent;
    LeaveCriticalSection(&guard);
    fit_window(window);
}
/* Finds the page's family and its proportions, from which the size of every cell follows. */
static int measure_family(void)
{
    static const wchar_t *const families[] = {L"EP Mono", L"Consolas", L"Courier New"};
    unsigned number;
    HDC dc = CreateCompatibleDC(NULL);
    if (!dc) return 0;
    for (number = fonts_added[0] ? 0 : 1; number < 3; ++number) {
        wchar_t face[64];
        TEXTMETRICW metrics;
        HFONT font = make_font(MEASURED_EM, 0, families[number]);
        HGDIOBJ previous;
        int is_found;
        if (!font) break;
        previous = SelectObject(dc, font);
        is_found = GetTextFaceW(dc, 64, face) && (!_wcsicmp(face, families[number]) || number == 2) && GetTextMetricsW(dc, &metrics) &&
                   metrics.tmHeight > 0 && metrics.tmAveCharWidth > 0;
        if (is_found) {
            page_family = families[number];
            font_height = metrics.tmHeight;
            font_advance = metrics.tmAveCharWidth;
            note_coverage(dc);
        }
        SelectObject(dc, previous);
        DeleteObject(font);
        if (is_found) break;
    }
    DeleteDC(dc);
    return page_family != NULL;
}
/* Gives the new window a size that suits its monitor, in the middle of the space that the taskbar leaves. */
static void place_window(HWND window)
{
    MONITORINFO monitor;
    RECT work;
    SIZE size;
    int columns_shown = START_COLUMNS, rows_shown = START_ROWS;
    EnterCriticalSection(&guard);
    if (dpi_for_window) monitor_dpi = (int)dpi_for_window(window);
    if (monitor_dpi < USUAL_DPI / 2) monitor_dpi = USUAL_DPI;
    LeaveCriticalSection(&guard);
    height_by_hand = wished_height();
    use_height(height_by_hand ? height_by_hand : usual_height());
    monitor.cbSize = sizeof monitor;
    if (!GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY), &monitor)) return;
    work = monitor.rcWork;
    for (;;) {
        size = with_frame(columns_shown * cell_width, rows_shown * cell_height);
        if (size.cx > work.right - work.left && columns_shown > FEWEST_COLUMNS) --columns_shown;
        else if (size.cy > work.bottom - work.top && rows_shown > FEWEST_ROWS) --rows_shown;
        else break;
    }
    /* Strong scaling on a small monitor: the window fills the space, and fit_window() makes the letters smaller. */
    if (size.cx > work.right - work.left) size.cx = work.right - work.left;
    if (size.cy > work.bottom - work.top) size.cy = work.bottom - work.top;
    SetWindowPos(window, NULL, work.left + (work.right - work.left - size.cx) / 2, work.top + (work.bottom - work.top - size.cy) / 2,
                 size.cx, size.cy, SWP_NOZORDER | SWP_NOACTIVATE);
}
/* Selects a font that has a letter. Returns the letter to draw: the same one, a similar one, or a question mark. */
static uint32_t choose_symbol(HDC dc, uint32_t letter)
{
    static const uint16_t similar[][2] = {{0x25C9, 0x25CF}, {0x25B8, 0x25BA}, {0x25AA, 0x25A0}};
    unsigned number;
    WCHAR text[2];
    const int units = wide_letter(letter, text);
    for (number = 0; number < SYMBOL_FONTS; ++number) {
        SelectObject(dc, symbol_fonts[number]);
        if (has_letter(dc, text, units)) return letter;
    }
    for (number = 0; number < sizeof similar / sizeof *similar; ++number)
        if (similar[number][0] == letter) return choose_symbol(dc, similar[number][1]);
    return '?';
}
/* How wide the ink of a symbol is. `left` is where it begins. Fonts give arrows and triangles more room than a cell has, or less than
   they need, so only the ink counts. */
static int symbol_width(HDC dc, const WCHAR *text, int units, int *left)
{
    SIZE size;
    ABC widths;
    *left = 0;
    GetTextExtentPoint32W(dc, text, units, &size);
    if (units == 1 && GetCharABCWidthsW(dc, text[0], text[0], &widths)) {
        *left = widths.abcA;
        return (int)widths.abcB;
    }
    return size.cx;
}
/* The selected font, made so narrow that a letter of this width fits into a cell. */
static HFONT narrower_font(HDC dc, int width)
{
    LOGFONTW description;
    TEXTMETRICW metrics;
    if (!GetObjectW(GetCurrentObject(dc, OBJ_FONT), sizeof description, &description) || !GetTextMetricsW(dc, &metrics)) return NULL;
    description.lfWidth = metrics.tmAveCharWidth * cell_width / width;
    if (description.lfWidth < 1) description.lfWidth = 1;
    return CreateFontIndirectW(&description);
}
/* Paint one compatible run with fixed advances; unusual glyphs are clipped cells. */
static void paint_run(HDC dc, Cell *cells, int count, int row, int column,
                      const COLORREF colors[16], Colors page)
{
    RECT area = {column*cell_width, row*cell_height, (column+count)*cell_width, (row+1)*cell_height};
    COLORREF ink = colors[cells[0].colors & 15], paper = colors[(cells[0].colors >> 4) & 15];
    unsigned look = cells[0].colors >> LOOK_SHIFT;
    WCHAR text[MOST_COLUMNS];
    int advances[MOST_COLUMNS], offset;
    const int thickness = cell_height < 40 ? 1 : cell_height / 20; /* Of the lines under and through letters. */
    if (cells[0].shade) {
        int difference;
        paper = mixture(colors[(page >> 4) & 15], colors[page & 15], cells[0].shade);
        difference = abs((int)GetRValue(ink)-(int)GetRValue(paper))*3 + abs((int)GetGValue(ink)-(int)GetGValue(paper))*6 + abs((int)GetBValue(ink)-(int)GetBValue(paper));
        if (difference < 700) ink = GetRValue(paper)*3+GetGValue(paper)*6+GetBValue(paper) > 1275 ? RGB(0,0,0) : RGB(255,255,255);
    }
    if (look & (LOOK_HIDDEN | LOOK_RAISED_OR_SMALL)) ink = mixture(ink, paper, 50);
    fill_rectangle(dc, &area, paper);
    SelectObject(dc, fonts[(look & LOOK_BOLD ? 1 : 0) | (look & LOOK_ITALIC ? 2 : 0)]);
    SetTextColor(dc, ink);
    SetBkMode(dc, TRANSPARENT);
    for (offset = 0; offset < count; ++offset) {
        ShapePart parts[MOST_SHAPE_PARTS];
        int part_count, shade, part;
        if (is_ordinary(cells[offset].letter)) continue;
        part_count = line_shape(cells[offset].letter, cell_width, cell_height, parts);
        shade = shade_percent(cells[offset].letter);
        RECT cell = {area.left+offset*cell_width, area.top, area.left+(offset+1)*cell_width, area.bottom};
        if (part_count || shade) {
            if (shade) fill_rectangle(dc, &cell, mixture(paper, ink, shade));
            for (part = 0; part < part_count; ++part) {
                RECT rectangle = {cell.left+parts[part].left, cell.top+parts[part].top, cell.left+parts[part].right, cell.top+parts[part].bottom};
                fill_rectangle(dc, &rectangle, ink);
            }
        } else {
            WCHAR scalar[2];
            const int saved = SaveDC(dc);
            const int units = wide_letter(choose_symbol(dc, cells[offset].letter), scalar);
            int left, width = symbol_width(dc, scalar, units, &left);
            HFONT narrow = NULL;
            IntersectClipRect(dc, cell.left, cell.top, cell.right, cell.bottom);
            if (width > cell_width + 2) { /* Windows counts the soft edges, a dot on each side. */
                narrow = narrower_font(dc, width);
                if (narrow) {
                    SelectObject(dc, narrow);
                    width = symbol_width(dc, scalar, units, &left);
                }
            }
            TextOutW(dc, cell.left+(cell_width-width)/2-left, cell.top, scalar, units);
            RestoreDC(dc, saved);
            if (narrow) DeleteObject(narrow);
        }
    }
    /* Normal glyphs share a single call with an explicit cell advance. */
    for (offset = 0; offset < count; ++offset) {
        text[offset] = is_ordinary(cells[offset].letter) ? (WCHAR)cells[offset].letter : L' ';
        advances[offset] = cell_width;
    }
    ExtTextOutW(dc, area.left, area.top, ETO_CLIPPED, &area, text, (UINT)count, advances);
    if (look & (LOOK_UNDERLINE | LOOK_DOUBLE_UNDERLINE)) {
        RECT rule = {area.left, area.bottom-2*thickness, area.right, area.bottom-thickness};
        fill_rectangle(dc, &rule, ink);
        if (look & LOOK_DOUBLE_UNDERLINE) {
            rule.top -= 2*thickness;
            rule.bottom -= 2*thickness;
            fill_rectangle(dc, &rule, ink);
        }
    }
    if (look & LOOK_STRIKE) {
        RECT rule = {area.left, area.top+cell_height/2, area.right, area.top+cell_height/2+thickness};
        fill_rectangle(dc, &rule, ink);
    }
}
/* Only untouched page blanks uncover the picture; styles and shading remain overlays. */
static int picture_blank(const Cell *cell, Colors page)
{
    return cell->letter == ' ' && cell->colors == page && !cell->shade;
}
/* A memory bitmap keeps both background and letters out of intermediate frames. */
static void paint_window(HWND window)
{
    PAINTSTRUCT paint;
    RECT client;
    HDC target = BeginPaint(window, &paint), buffer = CreateCompatibleDC(target);
    HBITMAP bitmap;
    HGDIOBJ previous;
    int row, has_picture;
    client = paint.rcPaint; /* Only what changed: a typed letter needs one row. */
    if (IsRectEmpty(&client)) client.right = client.left + 1, client.bottom = client.top + 1;
    bitmap = CreateCompatibleBitmap(target, client.right - client.left, client.bottom - client.top);
    previous = SelectObject(buffer, bitmap);
    SetViewportOrgEx(buffer, -client.left, -client.top, NULL);
    EnterCriticalSection(&guard);
    has_picture = picture_dots != NULL;
    if (!has_picture) LeaveCriticalSection(&guard);
    {
        COLORREF background;
        EnterCriticalSection(&guard);
        background = palette[(page_colors >> 4) & 15];
        LeaveCriticalSection(&guard);
        fill_rectangle(buffer, &client, background);
    }
    if (has_picture) {
        const int saved = SaveDC(buffer);
        /* Clip old pictures to the present cells and the damaged part of our bitmap. */
        IntersectClipRect(buffer, client.left, client.top, client.right, client.bottom);
        IntersectClipRect(buffer, 0, cell_height, columns * cell_width, (rows - 1) * cell_height);
        StretchDIBits(buffer, 0, cell_height, picture_info.header.biWidth, -picture_info.header.biHeight,
                      0, 0, picture_info.header.biWidth, -picture_info.header.biHeight,
                      picture_dots, (const BITMAPINFO *)&picture_info, DIB_RGB_COLORS, SRCCOPY);
        RestoreDC(buffer, saved);
    }
    for (row = client.top/cell_height; row*cell_height < client.bottom; ++row) {
        Cell snapshot[MOST_COLUMNS];
        COLORREF colors[16];
        Colors page;
        int count, column;
        EnterCriticalSection(&guard);
        count = row < rows && shown ? columns : 0;
        if (count) memcpy(snapshot, shown+(size_t)row*columns, (size_t)count*sizeof(Cell));
        memcpy(colors, palette, sizeof colors);
        page = page_colors;
        LeaveCriticalSection(&guard);
        for (column = 0; column < count;) {
            int end = column + 1;
            const int overlay = has_picture && row > 0 && row < rows - 1;
            if (overlay && picture_blank(snapshot + column, page)) {
                ++column;
                continue;
            }
            while (end < count && snapshot[end].colors == snapshot[column].colors && snapshot[end].shade == snapshot[column].shade &&
                   (!overlay || !picture_blank(snapshot + end, page))) ++end;
            paint_run(buffer, snapshot+column, end-column, row, column, colors, page);
            column = end;
        }
    }
    if (has_picture) LeaveCriticalSection(&guard);
    BitBlt(target, client.left, client.top, client.right-client.left, client.bottom-client.top, buffer, client.left, client.top, SRCCOPY);
    SelectObject(buffer, previous);
    DeleteObject(bitmap);
    DeleteDC(buffer);
    EndPaint(window, &paint);
}
/* Sample modifiers on the window thread, before Windows advances its key state. */
static uint32_t navigation(WPARAM key)
{
    uint32_t translated;
    int shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    int control = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    if (control && (GetKeyState(VK_MENU) & 0x8000)) return KEY_NONE;
    switch (key) {
    case VK_UP:
        translated = control ? KEY_NONE : KEY_UP;
        break;
    case VK_DOWN:
        translated = control ? KEY_NONE : KEY_DOWN;
        break;
    case VK_LEFT:
        translated = control ? KEY_CONTROL_LEFT : KEY_LEFT;
        break;
    case VK_RIGHT:
        translated = control ? KEY_CONTROL_RIGHT : KEY_RIGHT;
        break;
    case VK_HOME:
        translated = control ? KEY_CONTROL_HOME : KEY_HOME;
        break;
    case VK_END:
        translated = control ? KEY_CONTROL_END : KEY_END;
        break;
    case VK_PRIOR:
        translated = control ? KEY_NONE : KEY_PAGE_UP;
        break;
    case VK_NEXT:
        translated = control ? KEY_NONE : KEY_PAGE_DOWN;
        break;
    case VK_DELETE: return control ? KEY_NONE : KEY_DELETE;
    case VK_F1: return KEY_F1;
    case VK_F2: return KEY_F2;
    case VK_F3: return KEY_F3;
    case VK_F4: return KEY_F4;
    case VK_F5: return KEY_F5;
    case VK_F7: return KEY_F7;
    case VK_F10: return KEY_F10;
    default: return 0;
    }
    return translated && shift ? KEY_SHIFT + translated : translated;
}
/* Opens the clipboard, which another program may be using for a moment. */
static int open_clipboard(HWND window)
{
    int attempt;
    for (attempt = 0; attempt < 10; ++attempt) {
        if (attempt) Sleep(20);
        if (OpenClipboard(window)) return 1;
    }
    return 0;
}
/* Puts a text on the clipboard, which then owns its memory. 0 if it couldn't, and the memory is still ours. */
static int put_on_clipboard(HWND window, HANDLE text)
{
    int is_given;
    if (!open_clipboard(window)) return 0;
    is_given = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, text) != NULL;
    CloseClipboard();
    return is_given;
}
/* All synchronous Windows callbacks stay on the window thread. */
static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM word, LPARAM parameter)
{
    static WCHAR high_surrogate;
    switch (message) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT:
        paint_window(window);
        return 0;
    case MESSAGE_SHOW:
        InvalidateRect(window, NULL, FALSE);
        return 0;
    case MESSAGE_CURSOR:
        update_caret();
        return 0;
    case MESSAGE_MOUSE:
        if (!word) {
            release_mouse(window);
            wheel_remainder = 0;
        }
        return 0;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_MBUTTONDOWN:
    case WM_MBUTTONUP:
    case WM_RBUTTONDOWN:
    case WM_RBUTTONUP:
    case WM_MOUSEMOVE:
    case WM_MOUSEWHEEL:
        take_mouse(window, message, word, parameter);
        return 0;
    case MESSAGE_GIVE:
        return put_on_clipboard(window, (HANDLE)word);
    case MESSAGE_FIT:
        fit_window(window);
        return 0;
    case WM_DPICHANGED: { /* The window came to another monitor, or the user changed the scaling. */
        const RECT *place = (const RECT *)parameter;
        EnterCriticalSection(&guard);
        monitor_dpi = HIWORD(word);
        cells_changed = 1;
        LeaveCriticalSection(&guard);
        height_by_hand = wished_height();
        SetWindowPos(window, NULL, place->left, place->top, place->right-place->left, place->bottom-place->top, SWP_NOZORDER | SWP_NOACTIVATE);
        fit_window(window);
        return 0;
    }
    case WM_CAPTURECHANGED:
    case WM_CANCELMODE:
        release_mouse(window);
        return 0;
    case WM_NCLBUTTONDOWN:
    case WM_NCMBUTTONDOWN:
    case WM_NCRBUTTONDOWN:
    case WM_XBUTTONDOWN:
    case WM_XBUTTONUP:
    case WM_MOUSEHWHEEL:
        alt_tap = 0;
        break;
    case WM_SETFOCUS:
        focused = 1;
        update_caret();
        return 0;
    case WM_KILLFOCUS:
        alt_tap = 0;
        high_surrogate = 0;
        memset(character_origin, 0, sizeof character_origin);
        wheel_remainder = 0;
        release_mouse(window);
        focused = 0;
        update_caret();
        return 0;
    case WM_CLOSE:
        release_mouse(window);
        request_close();
        return 0;
    case WM_QUERYENDSESSION:
        release_mouse(window);
        request_close();
        ShutdownBlockReasonCreate(window, L"A document isn't saved in Electric Platen.");
        if (WaitForSingleObject(ending_event, 4000) == WAIT_OBJECT_0) return TRUE;
        return FALSE;
    case MESSAGE_STOP:
        release_mouse(window);
        ShutdownBlockReasonDestroy(window);
        DestroyWindow(window);
        return 0;
    case WM_DESTROY:
        release_mouse(window);
        PostQuitMessage(0);
        return 0;
    case WM_GETMINMAXINFO: {
        MINMAXINFO *limits = (MINMAXINFO *)parameter;
        const int height = height_by_hand && height_by_hand < usual_height() ? height_by_hand : usual_height();
        const SIZE smallest = with_frame(width_for_height(height)*FEWEST_COLUMNS, height*FEWEST_ROWS);
        limits->ptMinTrackSize.x = smallest.cx;
        limits->ptMinTrackSize.y = smallest.cy;
        return 0;
    }
    case WM_SIZING: {
        RECT *edge = (RECT *)parameter;
        const SIZE frame = with_frame(0, 0);
        const int width = edge->right-edge->left-frame.cx, room = edge->bottom-edge->top-frame.cy;
        const int height = choose_height(width, room);
        const int spare_width = width % width_for_height(height), spare_height = room % height;
        /* Only the edges that the user drags give way. */
        if (word == WMSZ_LEFT || word == WMSZ_TOPLEFT || word == WMSZ_BOTTOMLEFT) edge->left += spare_width;
        else if (word != WMSZ_TOP && word != WMSZ_BOTTOM) edge->right -= spare_width;
        if (word == WMSZ_TOP || word == WMSZ_TOPLEFT || word == WMSZ_TOPRIGHT) edge->top += spare_height;
        else if (word != WMSZ_LEFT && word != WMSZ_RIGHT) edge->bottom -= spare_height;
        return TRUE;
    }
    case WM_SIZE:
        release_mouse(window);
        if (word != SIZE_MINIMIZED) fit_window(window);
        return 0;
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN: {
        unsigned scan = ((unsigned long)parameter >> 16) & 511;
        int control = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        int alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
        uint32_t key;
        character_origin[scan] = 0;
        if (word == VK_MENU) {
            if (!(parameter & ((LPARAM)1 << 30))) alt_tap = !control;
        } else alt_tap = 0;
        /* AltGr belongs entirely to text input, including on layouts with dead keys. */
        if (control && alt) break;
        if (word == 'H' && control) character_origin[scan] = CHARACTER_CONTROL_H;
        if (word == VK_TAB && (GetKeyState(VK_SHIFT) & 0x8000)) character_origin[scan] = CHARACTER_SHIFT_TAB;
        if (message == WM_SYSKEYDOWN && alt &&
            ((word >= 'A' && word <= 'Z') || (word >= '0' && word <= '9'))) {
            character_origin[scan] = CHARACTER_ALT;
            enqueue(KEY_ALT + (uint32_t)(word >= 'A' ? word + 'a' - 'A' : word));
            return 0;
        }
        key = message == WM_KEYDOWN || (word == VK_F10 && !alt) ? navigation(word) : KEY_NONE;
        if (key) {
            enqueue(key);
            return 0;
        }
        break;
    }
    case WM_KEYUP:
    case WM_SYSKEYUP:
        if (word != VK_MENU) alt_tap = 0;
        break;
    case WM_SYSCOMMAND:
        if ((word & 0xfff0) == SC_KEYMENU && parameter == 0) {
            if (alt_tap) enqueue(KEY_ALT);
            alt_tap = 0;
            return 0;
        }
        break;
    case WM_SYSCHAR:
        if (character_origin[((unsigned long)parameter >> 16) & 511] & CHARACTER_ALT) return 0;
        break;
    case WM_CHAR:
        if (word >= 0xd800 && word <= 0xdbff) high_surrogate = (WCHAR)word;
        else {
            uint32_t letter = (uint32_t)word;
            if (word >= 0xdc00 && word <= 0xdfff) letter = high_surrogate ? 0x10000u+((high_surrogate-0xd800u)<<10)+(word-0xdc00u) : '?';
            else if (high_surrogate) enqueue('?');
            high_surrogate = 0;
            if (word == 8 && (character_origin[((unsigned long)parameter >> 16) & 511] & CHARACTER_CONTROL_H)) letter = KEY_CONTROL_BACKSPACE;
            if (word == 9 && (character_origin[((unsigned long)parameter >> 16) & 511] & CHARACTER_SHIFT_TAB)) letter = KEY_SHIFT + 9;
            enqueue(letter == 10 ? 13 : letter); /* Ctrl+Enter, as on Linux. */
        }
        return 0;
    }
    return DefWindowProcW(window, message, word, parameter);
}
/* Private fonts and GDI objects are created and released by their owner thread. */
static DWORD WINAPI run_window(void *unused)
{
    WNDCLASSW klass;
    MSG message;
    unsigned variant;
    wchar_t executable[MAX_PATH], *slash;
    static const wchar_t *names[] = {L"mono-r.ttf", L"mono-b.ttf", L"mono-i.ttf", L"mono-z.ttf"};
    (void)unused;
    GetModuleFileNameW(NULL, executable, MAX_PATH);
    slash = wcsrchr(executable, L'\\');
    if (slash) slash[1] = 0;
    for (variant = 0; variant < 4; ++variant) {
        if (wcslen(executable)+32 < MAX_PATH) {
            wcscpy(font_paths[variant], executable);
            wcscat(font_paths[variant], L"fonts\\");
            wcscat(font_paths[variant], names[variant]);
            fonts_added[variant] = AddFontResourceExW(font_paths[variant], FR_PRIVATE, NULL);
        }
    }
    if (!measure_family() || !use_height(USUAL_HEIGHT)) goto finished;
    memset(&klass, 0, sizeof klass);
    klass.lpfnWndProc = window_proc;
    klass.hInstance = GetModuleHandleW(NULL);
    klass.lpszClassName = L"ElectricPlaten";
    klass.hCursor = LoadCursor(NULL, IDC_ARROW);
    klass.hIcon = LoadIconW(klass.hInstance, MAKEINTRESOURCEW(1)); /* From windows.rc. */
    if (!RegisterClassW(&klass)) goto finished;
    window_handle = CreateWindowExW(0,L"ElectricPlaten",L"Electric Platen",WS_OVERLAPPEDWINDOW,CW_USEDEFAULT,CW_USEDEFAULT,
        CW_USEDEFAULT,CW_USEDEFAULT,NULL,NULL,klass.hInstance,NULL);
    if (!window_handle) goto unregister_class;
    place_window(window_handle);
    ShowWindow(window_handle, SW_SHOW);
    fit_window(window_handle);
    opening_ok = 1;
    SetEvent(ready_event);
    while (GetMessageW(&message,NULL,0,0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
unregister_class:
    UnregisterClassW(L"ElectricPlaten", klass.hInstance);
finished:
    for (variant = 0; variant < 4; ++variant) {
        if (fonts[variant]) DeleteObject(fonts[variant]);
        if (fonts_added[variant]) RemoveFontResourceExW(font_paths[variant], FR_PRIVATE, NULL);
        fonts[variant] = NULL;
        fonts_added[variant] = 0;
    }
    for (variant = 0; variant < SYMBOL_FONTS; ++variant) {
        if (symbol_fonts[variant]) DeleteObject(symbol_fonts[variant]);
        symbol_fonts[variant] = NULL;
    }
    SetEvent(ready_event);
    return 0;
}
/* Resize only on the main thread, swapping both tables atomically for painters. What was there stays until it is drawn anew.
   Returns 0 without memory, and then the old size stays. */
static int resize_cells(void)
{
    int new_rows, new_columns;
    Cell *new_editable, *new_shown;
    size_t count, position;
    int row;
    EnterCriticalSection(&guard);
    new_rows = wanted_rows;
    new_columns = wanted_columns;
    LeaveCriticalSection(&guard);
    if (new_rows == rows && new_columns == columns) return 1;
    count = (size_t)new_rows*new_columns;
    new_editable = memory_resize(NULL, count*sizeof(Cell));
    new_shown = memory_resize(NULL, count*sizeof(Cell));
    if (!new_editable || !new_shown) {
        memory_free(new_editable);
        memory_free(new_shown);
        return 0;
    }
    memset(new_editable, 0, count*sizeof(Cell));
    for (position = 0; position < count; ++position) {
        new_editable[position].letter = ' ';
        new_editable[position].colors = color_for(COLOR_PAGE);
    }
    for (row = 0; row < rows && row < new_rows; ++row)
        memcpy(new_editable+(size_t)row*new_columns,editable+(size_t)row*columns,(size_t)(columns < new_columns ? columns : new_columns)*sizeof(Cell));
    memcpy(new_shown,new_editable,count*sizeof(Cell));
    EnterCriticalSection(&guard);
    memory_free(editable);
    memory_free(shown);
    editable = new_editable;
    shown = new_shown;
    rows = new_rows;
    columns = new_columns;
    LeaveCriticalSection(&guard);
    InvalidateRect(window_handle,NULL,FALSE); /* Also the strip that is left over beside the cells. */
    return 1;
}
/* Publish palette changes without exposing the mutable shared color tables. */
void screen_refresh_colors(void)
{
    int number;
    if (!initialized) return;
    EnterCriticalSection(&guard);
    for (number = 0; number < 16; ++number) palette[number] = RGB(wanted_colors[number][0],wanted_colors[number][1],wanted_colors[number][2]);
    page_colors = color_for(COLOR_PAGE);
    LeaveCriticalSection(&guard);
    if (window_handle) PostMessageW(window_handle,MESSAGE_SHOW,0,0);
}
/* Initialization failures use the same idempotent teardown as a normal exit. */
int screen_open(void)
{
    if (initialized) return opening_ok;
    InitializeCriticalSection(&guard);
    initialized = 1;
    opening_ok = 0;
    wanted_rows = START_ROWS;
    wanted_columns = START_COLUMNS;
    use_real_dots();
    ready_event = CreateEventW(NULL,TRUE,FALSE,NULL);
    key_event = CreateEventW(NULL,TRUE,FALSE,NULL);
    ending_event = CreateEventW(NULL,TRUE,FALSE,NULL);
    if (!ready_event || !key_event || !ending_event) goto failed;
    colors_choose(WANTED_COLORS);
    screen_refresh_colors();
    window_thread = CreateThread(NULL,0,run_window,NULL,0,NULL);
    if (!window_thread) goto failed;
    WaitForSingleObject(ready_event,INFINITE);
    if (!opening_ok || !resize_cells()) goto failed;
    EnterCriticalSection(&guard);
    resized = 0; /* The first size isn't a change. */
    cells_changed = 0;
    LeaveCriticalSection(&guard);
    return 1;
failed:
    screen_close();
    return 0;
}
/* Signal shutdown before joining so a session-end callback cannot deadlock us. */
void screen_close(void)
{
    if (!initialized) return;
    if (ending_event) SetEvent(ending_event);
    if (window_thread) {
        if (window_handle) PostMessageW(window_handle,MESSAGE_STOP,0,0);
        WaitForSingleObject(window_thread,INFINITE);
        CloseHandle(window_thread);
    }
    memory_free(editable);
    memory_free(shown);
    memory_free(picture_dots);
    picture_dots = NULL;
    picture_reopening = cells_changed = 0;
    editable = shown = NULL;
    if (ready_event) CloseHandle(ready_event);
    if (key_event) CloseHandle(key_event);
    if (ending_event) CloseHandle(ending_event);
    ready_event = key_event = ending_event = window_thread = NULL;
    window_handle = NULL;
    rows = columns = resized = close_mark = close_escapes = 0;
    key_head = key_tail = 0;
    mouse_is_used = paper_columns = height_by_hand = 0;
    memset(&held_mouse, 0, sizeof held_mouse);
    memset(character_origin, 0, sizeof character_origin);
    wheel_remainder = 0;
    alt_tap = 0;
    focused = caret_exists = 0;
    cursor_row = next_cursor_row = -1;
    DeleteCriticalSection(&guard);
    initialized = 0;
}
void screen_set_letter_size(int percent) { letter_percent = percent; }
/* What the wheel has made of it. */
int screen_letter_size(void)
{
    int percent;
    if (!initialized) return letter_percent;
    EnterCriticalSection(&guard);
    percent = letter_percent;
    LeaveCriticalSection(&guard);
    return percent;
}
/* Snapshot all dimensions together; opening again ends the special resize close. */
int screen_picture_size(int *width, int *height, const char **reason)
{
    *width = 0;
    *height = 0;
    *reason = NULL;
    if (!initialized) {
        *reason = "there is no window";
        return 0;
    }
    EnterCriticalSection(&guard);
    picture_reopening = 0;
    if (!window_handle || !opening_ok) *reason = "there is no window";
    else if (rows < 4) *reason = "the window needs at least four rows";
    else {
        *width = columns * cell_width;
        *height = (rows - 2) * cell_height;
    }
    LeaveCriticalSection(&guard);
    return *reason == NULL;
}
/* Copy into DIB-aligned rows on the main thread before publishing the immutable picture. */
int screen_picture_show(const uint8_t *dots, int width, int height, const uint32_t *colors, int count)
{
    PictureInfo information;
    uint8_t *copy, *previous;
    size_t stride;
    int row, number;
    if (!initialized || !dots || !colors || width < 1 || height < 1 || count < 1 || count > 256) return 0;
    stride = ((size_t)width + 3) & ~(size_t)3;
    if ((size_t)height > SIZE_MAX / stride) return 0;
    copy = memory_resize(NULL, stride * (size_t)height);
    if (!copy) return 0;
    memset(copy, 0, stride * (size_t)height);
    for (row = 0; row < height; ++row)
        memcpy(copy + (size_t)row * stride, dots + (size_t)row * (size_t)width, (size_t)width);
    memset(&information, 0, sizeof information);
    information.header.biSize = sizeof information.header;
    information.header.biWidth = width;
    information.header.biHeight = -height;
    information.header.biPlanes = 1;
    information.header.biBitCount = 8;
    information.header.biCompression = BI_RGB;
    information.header.biClrUsed = (DWORD)count;
    for (number = 0; number < count; ++number) {
        information.colors[number].rgbRed = (BYTE)(colors[number] >> 16);
        information.colors[number].rgbGreen = (BYTE)(colors[number] >> 8);
        information.colors[number].rgbBlue = (BYTE)colors[number];
    }
    EnterCriticalSection(&guard);
    previous = picture_dots;
    picture_dots = copy;
    picture_info = information;
    LeaveCriticalSection(&guard);
    memory_free(previous);
    InvalidateRect(window_handle, NULL, FALSE);
    return 1;
}
/* A resize keeps the last complete picture until replacement; a final close removes it. */
void screen_picture_hide(void)
{
    uint8_t *previous;
    if (!initialized) return;
    EnterCriticalSection(&guard);
    if (picture_reopening) {
        picture_reopening = 0;
        LeaveCriticalSection(&guard);
        return;
    }
    previous = picture_dots;
    picture_dots = NULL;
    LeaveCriticalSection(&guard);
    memory_free(previous);
    if (previous) InvalidateRect(window_handle, NULL, FALSE);
}
/* Monitor scaling is shared with the window thread, even before the next resize key. */
int screen_picture_dpi(void)
{
    int dpi;
    if (!initialized) return 150;
    EnterCriticalSection(&guard);
    dpi = 150 * monitor_dpi / USUAL_DPI;
    LeaveCriticalSection(&guard);
    return dpi;
}
/* The clipboard takes over this memory, so it can't come from memory.h. */
uint16_t *screen_clipboard_room(size_t units)
{
    uint16_t *room;
    copied_text = GlobalAlloc(GMEM_MOVEABLE, (units + 1) * sizeof *room);
    if (!copied_text) return NULL;
    room = GlobalLock(copied_text);
    if (!room) {
        GlobalFree(copied_text);
        copied_text = NULL;
        return NULL;
    }
    room[units] = 0;
    return room;
}
/* The window has to own what it gives, so its thread does that part. */
int screen_clipboard_give(int is_filled)
{
    was_given = 0;
    copied_number = GetClipboardSequenceNumber();
    if (copied_text) {
        GlobalUnlock(copied_text);
        if (is_filled && window_handle) was_given = SendMessageW(window_handle, MESSAGE_GIVE, (WPARAM)copied_text, 0) != 0;
        if (!was_given) GlobalFree(copied_text);
        copied_text = NULL;
    }
    return was_given;
}
/* What Windows took belongs to the window until another program copies. If it took nothing, the copy made here is still the newest
   one as long as the clipboard hasn't changed since. */
int screen_clipboard_is_ours(void)
{
    if (window_handle && GetClipboardOwner() == window_handle) return 1;
    return !was_given && GetClipboardSequenceNumber() == copied_number;
}
int screen_clipboard_has_text(void) { return IsClipboardFormatAvailable(CF_UNICODETEXT) != 0; }
/* Copies the text, so that other programs needn't wait for the clipboard while the document changes. */
uint16_t *screen_clipboard_take(size_t *units)
{
    HANDLE memory;
    uint16_t *copy = NULL;
    *units = 0;
    if (!open_clipboard(NULL)) return NULL;
    memory = GetClipboardData(CF_UNICODETEXT);
    if (memory) {
        const uint16_t *text = GlobalLock(memory);
        const size_t most = GlobalSize(memory) / sizeof *text;
        if (text) {
            size_t count = 0;
            while (count < most && text[count]) ++count;
            copy = memory_resize(NULL, (count + 1) * sizeof *copy);
            if (copy) {
                memcpy(copy, text, count * sizeof *copy);
                *units = count;
            }
            GlobalUnlock(memory);
        }
    }
    CloseClipboard();
    return copy;
}
/* The program says what the whole paper needs, and the window's thread fits the letters to it. */
void screen_paper_columns(int count)
{
    int is_new;
    if (!initialized) return;
    EnterCriticalSection(&guard);
    is_new = paper_columns != count;
    paper_columns = count;
    LeaveCriticalSection(&guard);
    if (is_new) PostMessageW(window_handle, MESSAGE_FIT, 0, 0);
}
/* The size changes only when screen_key() says so, never in the middle of a drawing. */
void screen_size(int *height, int *width)
{
    *height = rows;
    *width = columns;
}
/* Clip individual writes while retaining palette indices and true styles. */
void screen_letter(int row, int column, uint32_t letter, Colors colors)
{
    Cell *cell;
    if (row < 0 || row >= rows || column < 0 || column >= columns) return;
    cell = editable+(size_t)row*columns+column;
    cell->letter = letter;
    cell->colors = real_colors(colors);
    cell->shade = 0;
}
/* Decode UTF-8 without allocating an intermediate string. */
void screen_write(int row, int column, const char *text, size_t length, Colors colors)
{
    size_t place = 0;
    while (place < length && column < columns) {
        size_t size;
        uint32_t letter = letter_at(text,length,place,&size);
        screen_letter(row,column++,letter,colors);
        place += size;
    }
}
/* Document bytes use the selected document encoding rather than Windows ANSI. */
void screen_bytes(int row, int column, const uint8_t *bytes, unsigned count, int code_page, Colors colors)
{
    while (count--) screen_letter(row,column++,letter_from_byte(*bytes++,code_page),colors);
}
/* Clipping in the primitive also permits fills beginning outside the window. */
void screen_fill(int row, int column, int count, uint32_t letter, Colors colors)
{
    while (count-- > 0 && column < columns) screen_letter(row,column++,letter,colors);
}
/* Selected backgrounds remain intact, matching the Linux screen. */
void screen_shade(int row, int column, int count, int percent)
{
    if (row < 0 || row >= rows || column < 0) return;
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    while (count-- > 0 && column < columns) {
        Cell *cell = editable+(size_t)row*columns+column++;
        if ((cell->colors & 240) == (color_for(COLOR_PAGE) & 240)) cell->shade = (unsigned char)percent;
    }
}
/* Recoloring replaces styles and shading just as a fresh letter would. */
void screen_recolor(int row, int column, int count, Colors colors)
{
    if (row < 0 || row >= rows || column < 0) return;
    while (count-- > 0 && column < columns) {
        screen_letter(row,column,editable[(size_t)row*columns+column].letter,colors);
        ++column;
    }
}
/* The cursor moves on the screen together with the text around it. */
void screen_cursor(int row, int column)
{
    next_cursor_row = row;
    next_cursor_column = column;
}
/* Commit changed rows together, then ask the window to repaint asynchronously. */
void screen_show(void)
{
    int row, cursor_moved;
    if (!initialized) return;
    EnterCriticalSection(&guard);
    cursor_moved = cursor_row != next_cursor_row || cursor_column != next_cursor_column;
    cursor_row = next_cursor_row;
    cursor_column = next_cursor_column;
    for (row = 0; row < rows; ++row) {
        size_t start = (size_t)row*columns, size = (size_t)columns*sizeof(Cell);
        if (memcmp(shown+start,editable+start,size)) {
            RECT changed = {0,row*cell_height,columns*cell_width,(row+1)*cell_height};
            memcpy(shown+start,editable+start,size);
            InvalidateRect(window_handle,&changed,FALSE);
        }
    }
    LeaveCriticalSection(&guard);
    if (cursor_moved) PostMessageW(window_handle,MESSAGE_CURSOR,0,0);
}
/* The manual-reset event shares the lock with queue checks, preventing lost wakes. */
int screen_key_within(int tenths)
{
    int pending;
    if (!initialized) return 0;
    EnterCriticalSection(&guard);
    pending = close_mark || resized || key_head != key_tail;
    if (!pending) ResetEvent(key_event);
    LeaveCriticalSection(&guard);
    if (pending) return 1;
    return WaitForSingleObject(key_event,tenths < 0 ? INFINITE : (DWORD)tenths*100) == WAIT_OBJECT_0;
}
/* Poll through the same event path as a timed wait. */
int screen_key_waiting(void) { return screen_key_within(0); }
/* Keys that were typed before the user closed the window come first: else one of them could answer the question whether to save. */
uint32_t screen_key(void)
{
    for (;;) {
        uint32_t key = KEY_NONE;
        InputEvent input;
        int is_new_size = 0;
        if (!initialized) return KEY_NONE;
        screen_key_within(-1);
        EnterCriticalSection(&guard);
        gave_close = 0;
        if (resized) {
            resized = 0;
            is_new_size = wanted_rows != rows || wanted_columns != columns || cells_changed;
            cells_changed = 0;
        } else if (key_head != key_tail) {
            input = keys[key_tail];
            key = input.key;
            key_tail = (key_tail+1)%256;
        } else if (close_mark) {
            key = 27;
            gave_close = 1;
            if (++close_escapes >= 10) close_mark = 0;
        }
        LeaveCriticalSection(&guard);
        if (is_new_size && resize_cells()) {
            EnterCriticalSection(&guard);
            picture_reopening = picture_dots != NULL;
            LeaveCriticalSection(&guard);
            return KEY_RESIZED;
        }
        if (key == KEY_MOUSE) {
            mouse = input.report;
            /* A queued event may have arrived before the latest resize. */
            if (mouse.row >= rows) mouse.row = rows - 1;
            if (mouse.column >= columns) mouse.column = columns - 1;
            mouse_pair_clicks(input.milliseconds);
        }
        if (key) return key;
    }
}
/* The editor consumes a close request once after its nested boxes unwind. */
int screen_close_wanted(void)
{
    int wanted;
    if (!initialized) return 0;
    EnterCriticalSection(&guard);
    wanted = gave_close;
    gave_close = 0;
    if (wanted) close_mark = close_escapes = 0;
    LeaveCriticalSection(&guard);
    return wanted;
}
/* Post capture changes so the main thread never waits for a window callback. */
void screen_use_mouse(int wanted)
{
    if (!initialized) return;
    EnterCriticalSection(&guard);
    mouse_is_used = wanted != 0;
    if (window_handle) PostMessageW(window_handle, MESSAGE_MOUSE, wanted != 0, 0);
    LeaveCriticalSection(&guard);
}
/* Windows does not need slow-machine timing. */
unsigned screen_ticks(void) { return 0; }
uint32_t screen_time(void) { return (uint32_t)(GetTickCount64() * 18 / 1000); }
/* Nothing is left out here. */
/* Callers redraw inserted text through the ordinary cell table. */
int screen_insert(int behind, uint32_t letter)
{
    (void)behind;
    (void)letter;
    return 0;
}
/* Callers redraw moved rectangles through the ordinary cell table. */
int screen_move_rows(int top, int left, int height, int width, int distance)
{
    (void)top;
    (void)left;
    (void)height;
    (void)width;
    (void)distance;
    return 0;
}
