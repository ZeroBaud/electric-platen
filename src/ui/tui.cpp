#include "ui/tui.hpp"

#include <curses.h>

#include <algorithm>
#include <cwctype>
#include <filesystem>

#include "core/utf8.hpp"

namespace fs = std::filesystem;

namespace ep::ui {

namespace {

constexpr int kEsc = 27;

std::string strip_amp(const std::string& s) {
    std::string out;
    for (char c : s)
        if (c != '&') out.push_back(c);
    return out;
}

wchar_t hot_letter(const std::string& s) {
    auto pos = s.find('&');
    return pos == std::string::npos || pos + 1 >= s.size() ? 0 : std::towlower(static_cast<unsigned char>(s[pos + 1]));
}

// Draws a label with its & letter highlighted; returns its width.
int label(int y, int x, const std::string& s, int base, int key_attr) {
    int col = x;
    bool hot = false;
    for (char c : s) {
        if (c == '&') { hot = true; continue; }
        attrset(hot ? key_attr : base);
        mvaddch(y, col++, static_cast<unsigned char>(c));
        hot = false;
    }
    attrset(A_NORMAL);
    return col - x;
}

// After an Esc: a letter that follows at once means Alt+letter. Returns it,
// or 0 for Esc on its own.
wchar_t alt_letter() {
    timeout(50);
    wint_t next = 0;
    int s = get_wch(&next);
    timeout(-1);
    return s == OK ? static_cast<wchar_t>(next) : 0;
}

bool is_enter(int status, wint_t k) {
    return (status == KEY_CODE_YES && k == KEY_ENTER) || (status != KEY_CODE_YES && (k == L'\n' || k == L'\r'));
}

bool is_backspace(int status, wint_t k) {
    return (status == KEY_CODE_YES && k == KEY_BACKSPACE) || (status != KEY_CODE_YES && (k == 127 || k == 8));
}

}  // namespace

// --- Theme and drawing ------------------------------------------------------

void init_theme() {
    if (!has_colors()) return;
    start_color();
    init_pair(MENU, COLOR_BLACK, COLOR_WHITE);
    init_pair(MENU_SEL, COLOR_WHITE, COLOR_BLACK);
    init_pair(MENU_KEY, COLOR_RED, COLOR_WHITE);
    init_pair(TEXT, COLOR_WHITE, COLOR_BLUE);
    init_pair(FRAME, COLOR_WHITE, COLOR_BLUE);
    init_pair(BREAK, COLOR_CYAN, COLOR_BLUE);
    init_pair(STATUS, COLOR_BLACK, COLOR_CYAN);
    init_pair(DIALOG, COLOR_BLACK, COLOR_WHITE);
    init_pair(FIELD, COLOR_WHITE, COLOR_BLUE);
    init_pair(BUTTON_SEL, COLOR_WHITE, COLOR_BLACK);
}

int attr(Pair p) {
    if (has_colors()) {
        int a = COLOR_PAIR(p);
        if (p == FRAME || p == MENU_KEY) a |= A_BOLD;
        return a;
    }
    switch (p) {
        case MENU: case STATUS: case DIALOG: return A_REVERSE;
        case MENU_KEY: return A_REVERSE | A_UNDERLINE;
        case BREAK: return A_DIM;
        case FRAME: return A_BOLD;
        default: return A_NORMAL;
    }
}

int width_of(const std::string& utf8) { return static_cast<int>(from_utf8(utf8).size()); }

void text(int y, int x, const std::string& utf8, int max_width) {
    std::u32string t = from_utf8(utf8);
    if (max_width >= 0 && static_cast<int>(t.size()) > max_width) t.resize(static_cast<size_t>(max_width));
    std::wstring w(t.begin(), t.end());
    mvaddnwstr(y, x, w.c_str(), static_cast<int>(w.size()));
}

void fill(int y, int x, int h, int w, Pair p) {
    attrset(attr(p));
    for (int r = 0; r < h; ++r) mvhline(y + r, x, ' ', w);
    attrset(A_NORMAL);
}

void box(int y, int x, int h, int w, Pair p, const std::string& title) {
    fill(y, x, h, w, p);
    attrset(attr(p));
    mvhline(y, x + 1, ACS_HLINE, w - 2);
    mvhline(y + h - 1, x + 1, ACS_HLINE, w - 2);
    mvvline(y + 1, x, ACS_VLINE, h - 2);
    mvvline(y + 1, x + w - 1, ACS_VLINE, h - 2);
    mvaddch(y, x, ACS_ULCORNER);
    mvaddch(y, x + w - 1, ACS_URCORNER);
    mvaddch(y + h - 1, x, ACS_LLCORNER);
    mvaddch(y + h - 1, x + w - 1, ACS_LRCORNER);
    if (!title.empty()) {
        std::string t = " " + title + " ";
        int tw = std::min(width_of(t), w - 2);
        text(y, x + (w - tw) / 2, t, tw);
    }
    attrset(A_NORMAL);
}

// --- Menu bar ---------------------------------------------------------------

int MenuBar::x_of(int menu) const {
    // Help sits at the right-hand end, as in Word; the rest from the left.
    int x = 1;
    for (int i = 0; i < menu; ++i) x += width_of(strip_amp(menus_[i].title)) + 2;
    if (menu == static_cast<int>(menus_.size()) - 1 && strip_amp(menus_[menu].title) == "Help")
        x = std::max(x, COLS - width_of("Help") - 2);   // at the right end when there is room
    return x;
}

void MenuBar::draw(int highlighted) const {
    fill(0, 0, 1, COLS, MENU);
    for (int i = 0; i < static_cast<int>(menus_.size()); ++i) {
        int x = x_of(i);
        int base = i == highlighted ? attr(MENU_SEL) : attr(MENU);
        if (i == highlighted) {
            attrset(base);
            mvaddch(0, x - 1, ' ');
            mvaddch(0, x + width_of(strip_amp(menus_[i].title)), ' ');
        }
        label(0, x, menus_[i].title, base, i == highlighted ? base | A_UNDERLINE : attr(MENU_KEY));
    }
}

int MenuBar::menu_for_key(wchar_t letter) const {
    letter = static_cast<wchar_t>(std::towlower(static_cast<wint_t>(letter)));
    for (int i = 0; i < static_cast<int>(menus_.size()); ++i)
        if (hot_letter(menus_[i].title) == letter) return i;
    return -1;
}

int MenuBar::run(int start, const std::function<void()>& redraw, const std::function<void(const std::string&)>& help) {
    int current = start < 0 ? 0 : start;
    bool open = start >= 0;
    int n = static_cast<int>(menus_.size());
    while (true) {
        if (open) {
            int item = -1, move = 0;
            int chosen = pull_down(current, item, redraw, help, move);
            if (move != 0) { current = ((current + move) % n + n) % n; continue; }
            return chosen;
        }
        redraw();
        draw(current);
        help("Choose a menu: arrows and Enter, or its letter. Esc cancels.");
        refresh();
        wint_t k = 0;
        int status = get_wch(&k);
        if (status == ERR) continue;
        if (status == KEY_CODE_YES) {
            if (k == KEY_LEFT) current = (current + n - 1) % n;
            else if (k == KEY_RIGHT) current = (current + 1) % n;
            else if (k == KEY_DOWN || k == KEY_ENTER) open = true;
            continue;
        }
        if (k == kEsc) {
            int m = menu_for_key(alt_letter());
            if (m < 0) return 0;
            current = m;
            open = true;
            continue;
        }
        if (k == L'\n' || k == L'\r') { open = true; continue; }
        int m = menu_for_key(static_cast<wchar_t>(k));
        if (m >= 0) { current = m; open = true; }
    }
}

int MenuBar::pull_down(int menu, int& item, const std::function<void()>& redraw,
                       const std::function<void(const std::string&)>& help, int& move) {
    const auto& items = menus_[menu].items;
    int count = static_cast<int>(items.size());
    int width = 0;
    for (const auto& it : items) width = std::max(width, width_of(strip_amp(it.label)));
    width += 4;
    int x = std::min(std::max(x_of(menu) - 1, 0), std::max(COLS - width, 0));
    auto next = [&](int from, int step) {
        for (int i = 1; i <= count; ++i) {
            int j = ((from + step * i) % count + count) % count;
            if (items[j].command != 0) return j;
        }
        return from;
    };
    if (item < 0) item = next(-1, 1);
    while (true) {
        redraw();
        draw(menu);
        box(1, x, count + 2, width, MENU);
        for (int i = 0; i < count; ++i) {
            int y = 2 + i;
            if (items[i].command == 0) {
                attrset(attr(MENU));
                mvaddch(y, x, ACS_LTEE);
                mvhline(y, x + 1, ACS_HLINE, width - 2);
                mvaddch(y, x + width - 1, ACS_RTEE);
                continue;
            }
            int base = i == item ? attr(MENU_SEL) : attr(MENU);
            if (!items[i].enabled) base |= A_DIM;
            attrset(base);
            mvhline(y, x + 1, ' ', width - 2);
            label(y, x + 2, items[i].label, base, items[i].enabled ? (i == item ? base | A_UNDERLINE : attr(MENU_KEY)) : base);
        }
        help(items[item].enabled ? items[item].help : items[item].help + " (not available yet)");
        refresh();
        wint_t k = 0;
        int status = get_wch(&k);
        if (status == ERR) continue;
        if (status == KEY_CODE_YES) {
            if (k == KEY_UP) item = next(item, -1);
            else if (k == KEY_DOWN) item = next(item, 1);
            else if (k == KEY_LEFT) { move = -1; return 0; }
            else if (k == KEY_RIGHT) { move = 1; return 0; }
            else if (k == KEY_ENTER && items[item].enabled) return items[item].command;
            continue;
        }
        if (k == kEsc) {
            int m = menu_for_key(alt_letter());   // Alt+letter jumps to that menu
            if (m < 0) return 0;
            move = m - menu;
            if (move == 0) continue;
            return 0;
        }
        if ((k == L'\n' || k == L'\r')) {
            if (items[item].enabled) return items[item].command;
            beep();
            continue;
        }
        for (int i = 0; i < count; ++i)
            if (items[i].command && hot_letter(items[i].label) == static_cast<wchar_t>(std::towlower(k))) {
                if (items[i].enabled) return items[i].command;
                item = i;
                beep();
            }
    }
}

// --- Dialogs ------------------------------------------------------------------

namespace {

void buttons_row(int y, int x0, int w, const std::vector<std::string>& buttons, int focus) {
    int total = 0;
    for (const auto& b : buttons) total += width_of(b) + 6;
    int x = x0 + std::max((w - total) / 2, 1);
    for (int i = 0; i < static_cast<int>(buttons.size()); ++i) {
        attrset(i == focus ? attr(BUTTON_SEL) : attr(DIALOG));
        text(y, x, "< " + buttons[i] + " >");
        x += width_of(buttons[i]) + 6;
    }
    attrset(A_NORMAL);
}

}  // namespace

int ask(const Redraw& redraw, const std::string& title, const std::vector<std::string>& lines,
        const std::vector<std::string>& buttons, int focus) {
    int w = 0;
    for (const auto& l : lines) w = std::max(w, width_of(l));
    int bw = 0;
    for (const auto& b : buttons) bw += width_of(b) + 6;
    w = std::min(std::max({w + 6, bw + 4, width_of(title) + 6}), COLS);
    int h = static_cast<int>(lines.size()) + 5;
    int y = std::max((LINES - h) / 2, 0), x = std::max((COLS - w) / 2, 0);
    while (true) {
        redraw();
        box(y, x, h, w, DIALOG, title);
        attrset(attr(DIALOG));
        for (size_t i = 0; i < lines.size(); ++i) {
            int lw = width_of(lines[i]);
            text(y + 2 + static_cast<int>(i), x + std::max((w - lw) / 2, 1), lines[i], w - 2);
        }
        buttons_row(y + h - 2, x, w, buttons, focus);
        curs_set(0);
        refresh();
        wint_t k = 0;
        int status = get_wch(&k);
        if (status == ERR) continue;
        int n = static_cast<int>(buttons.size());
        if (status == KEY_CODE_YES) {
            if (k == KEY_LEFT || k == KEY_BTAB) focus = (focus + n - 1) % n;
            else if (k == KEY_RIGHT) focus = (focus + 1) % n;
            else if (k == KEY_ENTER) { curs_set(1); return focus; }
            continue;
        }
        if (k == kEsc) { curs_set(1); return -1; }
        if (k == L'\t') { focus = (focus + 1) % n; continue; }
        if (k == L'\n' || k == L'\r') { curs_set(1); return focus; }
        for (int i = 0; i < n; ++i)
            if (!buttons[i].empty() && std::towlower(static_cast<unsigned char>(buttons[i][0])) == std::towlower(k)) {
                curs_set(1);
                return i;
            }
    }
}

std::optional<std::string> file_dialog(const Redraw& redraw, const std::string& title,
                                       const std::string& initial, bool with_list, FormatChoice* format) {
    fs::path dir = fs::current_path();
    std::u32string name = from_utf8(initial);
    if (!initial.empty()) {
        fs::path p(initial);
        if (p.has_parent_path() && fs::is_directory(p.parent_path())) {
            dir = fs::absolute(p.parent_path());
            name = from_utf8(p.filename().string());
        }
    }
    std::vector<std::string> entries;   // "../", "name/", "file"
    auto list = [&] {
        entries.clear();
        std::vector<std::string> dirs, files;
        std::error_code ec;
        for (const auto& e : fs::directory_iterator(dir, ec)) {
            std::string n = e.path().filename().string();
            if (n.empty() || n[0] == '.') continue;
            (e.is_directory(ec) ? dirs : files).push_back(e.is_directory(ec) ? n + "/" : n);
        }
        std::sort(dirs.begin(), dirs.end());
        std::sort(files.begin(), files.end());
        if (dir.has_parent_path() && dir != dir.root_path()) entries.push_back("../");
        entries.insert(entries.end(), dirs.begin(), dirs.end());
        entries.insert(entries.end(), files.begin(), files.end());
    };
    if (with_list) list();
    if (format && format->suggest && !name.empty()) format->chosen = format->suggest(to_utf8(name));

    // Focus stops in Tab order: the field, the list (Open), the format
    // choice (Save As), then OK and Cancel.
    int focus = 0;
    int selected = 0, scroll = 0;
    const int list_focus = with_list ? 1 : -1;
    const int format_focus = format ? (with_list ? 2 : 1) : -1;
    const int buttons_focus = 1 + (with_list ? 1 : 0) + (format ? 1 : 0);
    const int list_h = with_list ? std::max(std::min(LINES - 14, 10), 3) : 0;
    const int w = std::min(COLS, 64);
    const int format_row = with_list ? list_h + 7 : 5;
    const int h = (with_list ? list_h + 9 : 7) + (format ? 2 : 0);
    const int y = std::max((LINES - h) / 2, 0), x = std::max((COLS - w) / 2, 0);
    const int field_w = w - 16;
    bool format_set_by_hand = false;
    auto suggest = [&] {
        if (format && !format_set_by_hand && format->suggest) format->chosen = format->suggest(to_utf8(name));
    };

    auto result = [&]() -> std::optional<std::string> {
        std::string n = to_utf8(name);
        if (n.empty()) return std::nullopt;
        fs::path p(n);
        return (p.is_absolute() ? p : dir / p).lexically_normal().string();
    };

    while (true) {
        redraw();
        box(y, x, h, w, DIALOG, title);
        attrset(attr(DIALOG));
        text(y + 2, x + 2, "File name:");
        fill(y + 2, x + 13, 1, field_w, FIELD);
        attrset(attr(FIELD));
        std::string shown = to_utf8(name);
        int over = width_of(shown) - (field_w - 1);
        if (over > 0) shown = to_utf8(name.substr(static_cast<size_t>(over)));
        text(y + 2, x + 13, shown, field_w);
        attrset(attr(DIALOG));
        std::string where = dir.string();
        if (width_of(where) > w - 4) where = "..." + where.substr(where.size() - static_cast<size_t>(w - 7));
        text(y + 3, x + 2, where, w - 4);
        if (with_list) {
            text(y + 5, x + 2, "Files:");
            fill(y + 6, x + 2, list_h, w - 4, FIELD);
            if (selected < scroll) scroll = selected;
            if (selected >= scroll + list_h) scroll = selected - list_h + 1;
            for (int i = 0; i < list_h && scroll + i < static_cast<int>(entries.size()); ++i) {
                bool sel = scroll + i == selected;
                attrset(sel && focus == list_focus ? attr(BUTTON_SEL) : sel ? attr(MENU) : attr(FIELD));
                text(y + 6 + i, x + 3, entries[static_cast<size_t>(scroll + i)], w - 6);
            }
        }
        if (format) {
            attrset(attr(DIALOG));
            text(y + format_row, x + 2, "Format:");
            int fx = x + 11;
            for (int i = 0; i < static_cast<int>(format->options.size()); ++i) {
                bool on = i == format->chosen;
                attrset(on && focus == format_focus ? attr(BUTTON_SEL) : attr(DIALOG));
                std::string label = std::string(on ? "(\u2022) " : "( ) ") + format->options[static_cast<size_t>(i)];
                text(y + format_row, fx, label);
                fx += width_of(label) + 3;
            }
            attrset(attr(DIALOG));
        }
        buttons_row(y + h - 2, x, w, {"OK", "Cancel"}, focus - buttons_focus);
        if (focus == 0) {
            curs_set(1);
            move(y + 2, x + 13 + std::min(static_cast<int>(name.size()), field_w - 1));
        } else {
            curs_set(0);
        }
        refresh();

        wint_t k = 0;
        int status = get_wch(&k);
        if (status == ERR) continue;
        const int stops = buttons_focus + 2;
        if (status != KEY_CODE_YES && k == kEsc) { curs_set(1); return std::nullopt; }
        if ((status != KEY_CODE_YES && k == L'\t') || (status == KEY_CODE_YES && k == KEY_BTAB)) {
            focus = (focus + (k == L'\t' ? 1 : stops - 1)) % stops;
            continue;
        }
        if (is_enter(status, k)) {
            if (focus == buttons_focus + 1) { curs_set(1); return std::nullopt; }   // Cancel
            if (focus == list_focus && !entries.empty()) {
                const std::string& e = entries[static_cast<size_t>(selected)];
                if (e.back() == '/') {
                    dir = (e == "../" ? dir.parent_path() : dir / e.substr(0, e.size() - 1));
                    list();
                    selected = scroll = 0;
                    continue;
                }
                name = from_utf8(e);
            }
            // A folder typed into the field opens it in the list.
            fs::path typed = dir / fs::path(to_utf8(name));
            if (with_list && !name.empty() && fs::is_directory(typed)) {
                dir = typed.lexically_normal();
                name.clear();
                list();
                selected = scroll = 0;
                continue;
            }
            auto r = result();
            if (r) { curs_set(1); return r; }
            beep();
            continue;
        }
        if (focus == 0) {
            if (is_backspace(status, k)) { if (!name.empty()) name.pop_back(); }
            else if (status != KEY_CODE_YES && k >= 32 && k != 127) name.push_back(static_cast<char32_t>(k));
            else if (status == KEY_CODE_YES && k == KEY_DOWN && with_list) focus = list_focus;
            suggest();
        } else if (focus == format_focus) {
            // Left, Right or Space switch the choice; it then stays as set.
            int n = static_cast<int>(format->options.size());
            if ((status == KEY_CODE_YES && (k == KEY_LEFT || k == KEY_RIGHT)) || (status != KEY_CODE_YES && k == L' ')) {
                format->chosen = (format->chosen + (k == KEY_LEFT && status == KEY_CODE_YES ? n - 1 : 1)) % n;
                format_set_by_hand = true;
            }
        } else if (focus == list_focus && status == KEY_CODE_YES) {
            int n = static_cast<int>(entries.size());
            if (k == KEY_UP && selected > 0) --selected;
            else if (k == KEY_DOWN && selected + 1 < n) ++selected;
            else if (k == KEY_PPAGE) selected = std::max(selected - list_h, 0);
            else if (k == KEY_NPAGE) selected = std::min(selected + list_h, std::max(n - 1, 0));
            if (n > 0 && entries[static_cast<size_t>(selected)].back() != '/') name = from_utf8(entries[static_cast<size_t>(selected)]);
            suggest();
        } else if (focus >= buttons_focus && status == KEY_CODE_YES && (k == KEY_LEFT || k == KEY_RIGHT)) {
            focus = focus == buttons_focus ? buttons_focus + 1 : buttons_focus;
        }
    }
}

}  // namespace ep::ui
