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

// A label without the & that marks its hot letter.
std::string strip_ampersand(const std::string& label_text) {
    std::string stripped;
    for (char character : label_text)
        if (character != '&') stripped.push_back(character);
    return stripped;
}

// The letter after the &, in lower case, or 0 if there is none.
wchar_t hot_letter(const std::string& label_text) {
    auto ampersand = label_text.find('&');
    if (ampersand == std::string::npos || ampersand + 1 >= label_text.size()) return 0;
    return std::towlower(static_cast<unsigned char>(label_text[ampersand + 1]));
}

// Draws a label with its & letter highlighted; returns its width.
int draw_label(int row, int column, const std::string& label_text, int base_attribute, int hot_attribute) {
    int next_column = column;
    bool next_is_hot = false;
    for (char character : label_text) {
        if (character == '&') { next_is_hot = true; continue; }
        attrset(next_is_hot ? hot_attribute : base_attribute);
        mvaddch(row, next_column++, static_cast<unsigned char>(character));
        next_is_hot = false;
    }
    attrset(A_NORMAL);
    return next_column - column;
}

// After an Esc: a letter that follows at once means Alt+letter. Returns it,
// or 0 for Esc on its own.
wchar_t alt_letter() {
    timeout(50);
    wint_t next_key = 0;
    int status = get_wch(&next_key);
    timeout(-1);
    return status == OK ? static_cast<wchar_t>(next_key) : 0;
}

bool is_enter(int status, wint_t key) {
    return (status == KEY_CODE_YES && key == KEY_ENTER) || (status != KEY_CODE_YES && (key == L'\n' || key == L'\r'));
}

bool is_backspace(int status, wint_t key) {
    return (status == KEY_CODE_YES && key == KEY_BACKSPACE) || (status != KEY_CODE_YES && (key == 127 || key == 8));
}

}  // namespace

bool choice_dialog(const Redraw& redraw, const std::string& title, std::vector<ChoiceRow>& rows) {
    // Tab order: the rows, then OK, then Cancel.
    const int row_count = static_cast<int>(rows.size());
    const int ok_focus = row_count;
    const int cancel_focus = row_count + 1;
    const int focus_stops = row_count + 2;
    int focus = 0;
    while (true) {
        redraw();
        const int width = std::min(COLS - 2, 64);
        const int visible_rows = std::max(1, std::min(row_count, LINES - 9));
        const int height = visible_rows + 7;   // borders, blank lines, hint and buttons
        const int top = std::max(0, (LINES - height) / 2);
        const int left = std::max(0, (COLS - width) / 2);
        box(top, left, height, width, DIALOG, title);

        // Scroll just far enough to keep the focused row in view.
        const int first_visible = std::clamp(focus - visible_rows + 1, 0, std::max(0, row_count - visible_rows));
        for (int row_index = first_visible; row_index < std::min(row_count, first_visible + visible_rows); ++row_index) {
            const ChoiceRow& row = rows[static_cast<size_t>(row_index)];
            attrset(attribute(row_index == focus ? BUTTON_SEL : DIALOG));
            text(top + 2 + row_index - first_visible, left + 2,
                 row.label + ": " + row.options[static_cast<size_t>(row.chosen)], width - 4);
        }
        attrset(attribute(DIALOG));
        text(top + height - 4, left + 2, "Left/Right/Space: change; Tab: next", width - 4);
        attrset(attribute(focus == ok_focus ? BUTTON_SEL : DIALOG));
        text(top + height - 2, left + 3, "[ OK ]");
        attrset(attribute(focus == cancel_focus ? BUTTON_SEL : DIALOG));
        text(top + height - 2, left + 13, "[ Cancel ]");
        curs_set(0);
        refresh();

        wint_t key = 0;
        const int status = get_wch(&key);   // OK: a character; KEY_CODE_YES: a special key
        if (status == ERR) continue;
        if (status == OK && key == kEsc) return false;
        if (is_enter(status, key)) return focus != cancel_focus;

        const bool forward = (status == OK && key == L'\t') || (status == KEY_CODE_YES && key == KEY_DOWN);
        const bool backward = status == KEY_CODE_YES && (key == KEY_UP || key == KEY_BTAB);
        const bool previous_option = status == KEY_CODE_YES && key == KEY_LEFT;
        const bool next_option = (status == OK && key == L' ') || (status == KEY_CODE_YES && key == KEY_RIGHT);
        if (forward) {
            focus = (focus + 1) % focus_stops;
        } else if (backward) {
            focus = (focus + focus_stops - 1) % focus_stops;
        } else if (previous_option || next_option) {
            if (focus >= row_count) {   // on a button: go to the other one
                focus = focus == ok_focus ? cancel_focus : ok_focus;
                continue;
            }
            ChoiceRow& row = rows[static_cast<size_t>(focus)];
            const int option_count = static_cast<int>(row.options.size());
            row.chosen = (row.chosen + (previous_option ? option_count - 1 : 1)) % option_count;
            row.changed = true;
            // Choosing one of a group (such as the two kinds of capitals)
            // turns the others off.
            if (row.exclusive_group && row.chosen) {
                for (int other_index = 0; other_index < row_count; ++other_index) {
                    ChoiceRow& other = rows[static_cast<size_t>(other_index)];
                    if (other_index == focus || other.exclusive_group != row.exclusive_group) continue;
                    other.chosen = 0;
                    other.changed = true;
                }
            }
        }
    }
}

// --- Theme and drawing ------------------------------------------------------

void init_theme() {
    if (!has_colors()) return;
    start_color();
    init_pair(MENU, COLOR_BLACK, COLOR_WHITE);
    init_pair(MENU_SEL, COLOR_WHITE, COLOR_BLACK);
    init_pair(MENU_KEY, COLOR_RED, COLOR_WHITE);
    init_pair(FORMAT_YELLOW, COLOR_YELLOW, COLOR_BLUE);
    init_pair(FORMAT_GREEN, COLOR_GREEN, COLOR_BLUE);
    init_pair(FORMAT_RED, COLOR_RED, COLOR_BLUE);
    init_pair(FORMAT_CYAN, COLOR_CYAN, COLOR_BLUE);
    init_pair(FORMAT_BLACK, COLOR_BLACK, COLOR_BLUE);
    init_pair(FORMAT_MAGENTA, COLOR_MAGENTA, COLOR_BLUE);
    init_pair(TEXT, COLOR_WHITE, COLOR_BLUE);
    init_pair(FRAME, COLOR_WHITE, COLOR_BLUE);
    init_pair(BREAK, COLOR_CYAN, COLOR_BLUE);
    init_pair(USER_BREAK, COLOR_YELLOW, COLOR_BLUE);
    init_pair(SECTION_BREAK, COLOR_GREEN, COLOR_BLUE);
    init_pair(STATUS, COLOR_BLACK, COLOR_CYAN);
    init_pair(DIALOG, COLOR_BLACK, COLOR_WHITE);
    init_pair(FIELD, COLOR_WHITE, COLOR_BLUE);
    init_pair(BUTTON_SEL, COLOR_WHITE, COLOR_BLACK);
}

int attribute(Pair pair) {
    if (has_colors()) {
        int result = COLOR_PAIR(pair);
        if (pair == FRAME || pair == MENU_KEY) result |= A_BOLD;
        return result;
    }
    switch (pair) {
        case MENU: case STATUS: case DIALOG: return A_REVERSE;
        case MENU_KEY: return A_REVERSE | A_UNDERLINE;
        case BREAK: return A_DIM;
        case FRAME: return A_BOLD;
        default: return A_NORMAL;
    }
}

int width_of(const std::string& utf8_text) { return static_cast<int>(from_utf8(utf8_text).size()); }

void text(int row, int column, const std::string& utf8_text, int max_width) {
    std::u32string characters = from_utf8(utf8_text);
    if (max_width >= 0 && static_cast<int>(characters.size()) > max_width) characters.resize(static_cast<size_t>(max_width));
    std::wstring wide_text(characters.begin(), characters.end());
    mvaddnwstr(row, column, wide_text.c_str(), static_cast<int>(wide_text.size()));
}

void fill(int row, int column, int height, int width, Pair pair) {
    attrset(attribute(pair));
    for (int row_offset = 0; row_offset < height; ++row_offset) mvhline(row + row_offset, column, ' ', width);
    attrset(A_NORMAL);
}

void box(int top, int left, int height, int width, Pair pair, const std::string& title) {
    fill(top, left, height, width, pair);
    attrset(attribute(pair));
    mvhline(top, left + 1, ACS_HLINE, width - 2);
    mvhline(top + height - 1, left + 1, ACS_HLINE, width - 2);
    mvvline(top + 1, left, ACS_VLINE, height - 2);
    mvvline(top + 1, left + width - 1, ACS_VLINE, height - 2);
    mvaddch(top, left, ACS_ULCORNER);
    mvaddch(top, left + width - 1, ACS_URCORNER);
    mvaddch(top + height - 1, left, ACS_LLCORNER);
    mvaddch(top + height - 1, left + width - 1, ACS_LRCORNER);
    if (!title.empty()) {
        std::string title_text = " " + title + " ";
        int title_width = std::min(width_of(title_text), width - 2);
        text(top, left + (width - title_width) / 2, title_text, title_width);
    }
    attrset(A_NORMAL);
}

// --- Menu bar ---------------------------------------------------------------

int MenuBar::column_of(int menu) const {
    // Help sits at the right-hand end, as in Word; the rest from the left.
    int column = 1;
    for (int menu_index = 0; menu_index < menu; ++menu_index)
        column += width_of(strip_ampersand(menus_[menu_index].title)) + 2;
    if (menu == static_cast<int>(menus_.size()) - 1 && strip_ampersand(menus_[menu].title) == "Help")
        column = std::max(column, COLS - width_of("Help") - 2);   // at the right end when there is room
    return column;
}

void MenuBar::draw(int highlighted) const {
    fill(0, 0, 1, COLS, MENU);
    for (int menu_index = 0; menu_index < static_cast<int>(menus_.size()); ++menu_index) {
        int column = column_of(menu_index);
        int base_attribute = menu_index == highlighted ? attribute(MENU_SEL) : attribute(MENU);
        if (menu_index == highlighted) {
            attrset(base_attribute);
            mvaddch(0, column - 1, ' ');
            mvaddch(0, column + width_of(strip_ampersand(menus_[menu_index].title)), ' ');
        }
        draw_label(0, column, menus_[menu_index].title, base_attribute,
                   menu_index == highlighted ? base_attribute | A_UNDERLINE : attribute(MENU_KEY));
    }
}

int MenuBar::menu_for_key(wchar_t letter) const {
    letter = static_cast<wchar_t>(std::towlower(static_cast<wint_t>(letter)));
    for (int menu_index = 0; menu_index < static_cast<int>(menus_.size()); ++menu_index)
        if (hot_letter(menus_[menu_index].title) == letter) return menu_index;
    return -1;
}

int MenuBar::run(int start, const std::function<void()>& redraw, const std::function<void(const std::string&)>& help) {
    int current = start < 0 ? 0 : start;
    bool open = start >= 0;
    int menu_count = static_cast<int>(menus_.size());
    while (true) {
        if (open) {
            int item = -1, menu_step = 0;
            int chosen = pull_down(current, item, redraw, help, menu_step);
            if (menu_step != 0) { current = ((current + menu_step) % menu_count + menu_count) % menu_count; continue; }
            return chosen;
        }
        redraw();
        draw(current);
        help("Choose a menu: arrows and Enter, or its letter. Esc cancels.");
        refresh();
        wint_t key = 0;
        int status = get_wch(&key);
        if (status == ERR) continue;
        if (status == KEY_CODE_YES) {
            if (key == KEY_LEFT) current = (current + menu_count - 1) % menu_count;
            else if (key == KEY_RIGHT) current = (current + 1) % menu_count;
            else if (key == KEY_DOWN || key == KEY_ENTER) open = true;
            continue;
        }
        if (key == kEsc) {
            int chosen_menu = menu_for_key(alt_letter());
            if (chosen_menu < 0) return 0;
            current = chosen_menu;
            open = true;
            continue;
        }
        if (key == L'\n' || key == L'\r') { open = true; continue; }
        int chosen_menu = menu_for_key(static_cast<wchar_t>(key));
        if (chosen_menu >= 0) { current = chosen_menu; open = true; }
    }
}

int MenuBar::pull_down(int menu, int& item, const std::function<void()>& redraw,
                       const std::function<void(const std::string&)>& help, int& menu_step) {
    const auto& items = menus_[menu].items;
    int count = static_cast<int>(items.size());
    int width = 0;
    for (const auto& menu_item : items) width = std::max(width, width_of(strip_ampersand(menu_item.label)));
    width += 4;
    int left = std::min(std::max(column_of(menu) - 1, 0), std::max(COLS - width, 0));
    // The next item up (step -1) or down (step 1), going round and skipping separators.
    auto next_item = [&](int start_item, int step) {
        for (int steps_tried = 1; steps_tried <= count; ++steps_tried) {
            int candidate = ((start_item + step * steps_tried) % count + count) % count;
            if (items[candidate].command != 0) return candidate;
        }
        return start_item;
    };
    if (item < 0) item = next_item(-1, 1);
    while (true) {
        redraw();
        draw(menu);
        box(1, left, count + 2, width, MENU);
        for (int item_index = 0; item_index < count; ++item_index) {
            int row = 2 + item_index;
            if (items[item_index].command == 0) {
                attrset(attribute(MENU));
                mvaddch(row, left, ACS_LTEE);
                mvhline(row, left + 1, ACS_HLINE, width - 2);
                mvaddch(row, left + width - 1, ACS_RTEE);
                continue;
            }
            int base_attribute = item_index == item ? attribute(MENU_SEL) : attribute(MENU);
            if (!items[item_index].enabled) base_attribute |= A_DIM;
            attrset(base_attribute);
            mvhline(row, left + 1, ' ', width - 2);
            const int hot_attribute = !items[item_index].enabled ? base_attribute   // greyed out: no hot letter
                                    : item_index == item         ? base_attribute | A_UNDERLINE
                                                                 : attribute(MENU_KEY);
            draw_label(row, left + 2, items[item_index].label, base_attribute, hot_attribute);
        }
        help(items[item].enabled ? items[item].help : items[item].help + " (not available yet)");
        refresh();
        wint_t key = 0;
        int status = get_wch(&key);
        if (status == ERR) continue;
        if (status == KEY_CODE_YES) {
            if (key == KEY_UP) item = next_item(item, -1);
            else if (key == KEY_DOWN) item = next_item(item, 1);
            else if (key == KEY_LEFT) { menu_step = -1; return 0; }
            else if (key == KEY_RIGHT) { menu_step = 1; return 0; }
            else if (key == KEY_ENTER && items[item].enabled) return items[item].command;
            continue;
        }
        if (key == kEsc) {
            int chosen_menu = menu_for_key(alt_letter());   // Alt+letter jumps to that menu
            if (chosen_menu < 0) return 0;
            menu_step = chosen_menu - menu;
            if (menu_step == 0) continue;
            return 0;
        }
        if ((key == L'\n' || key == L'\r')) {
            if (items[item].enabled) return items[item].command;
            beep();
            continue;
        }
        for (int item_index = 0; item_index < count; ++item_index)
            if (items[item_index].command &&
                hot_letter(items[item_index].label) == static_cast<wchar_t>(std::towlower(key))) {
                if (items[item_index].enabled) return items[item_index].command;
                item = item_index;
                beep();
            }
    }
}

// --- Dialogs ------------------------------------------------------------------

namespace {

// Draws a dialog's buttons, centred. `focus` is the button highlighted, if any.
void buttons_row(int row, int dialog_left, int dialog_width, const std::vector<std::string>& buttons, int focus) {
    int total = 0;
    for (const auto& button : buttons) total += width_of(button) + 6;
    int column = dialog_left + std::max((dialog_width - total) / 2, 1);
    for (int button_index = 0; button_index < static_cast<int>(buttons.size()); ++button_index) {
        attrset(button_index == focus ? attribute(BUTTON_SEL) : attribute(DIALOG));
        text(row, column, "< " + buttons[button_index] + " >");
        column += width_of(buttons[button_index]) + 6;
    }
    attrset(A_NORMAL);
}

}  // namespace

int ask(const Redraw& redraw, const std::string& title, const std::vector<std::string>& lines,
        const std::vector<std::string>& buttons, int focus) {
    int width = 0;
    for (const auto& line : lines) width = std::max(width, width_of(line));
    int buttons_width = 0;
    for (const auto& button : buttons) buttons_width += width_of(button) + 6;
    width = std::min(std::max({width + 6, buttons_width + 4, width_of(title) + 6}), COLS);
    int height = static_cast<int>(lines.size()) + 5;
    int top = std::max((LINES - height) / 2, 0), left = std::max((COLS - width) / 2, 0);
    while (true) {
        redraw();
        box(top, left, height, width, DIALOG, title);
        attrset(attribute(DIALOG));
        for (size_t line_index = 0; line_index < lines.size(); ++line_index) {
            int line_width = width_of(lines[line_index]);
            text(top + 2 + static_cast<int>(line_index), left + std::max((width - line_width) / 2, 1),
                 lines[line_index], width - 2);
        }
        buttons_row(top + height - 2, left, width, buttons, focus);
        curs_set(0);
        refresh();
        wint_t key = 0;
        int status = get_wch(&key);
        if (status == ERR) continue;
        int button_count = static_cast<int>(buttons.size());
        if (status == KEY_CODE_YES) {
            if (key == KEY_LEFT || key == KEY_BTAB) focus = (focus + button_count - 1) % button_count;
            else if (key == KEY_RIGHT) focus = (focus + 1) % button_count;
            else if (key == KEY_ENTER) { curs_set(1); return focus; }
            continue;
        }
        if (key == kEsc) { curs_set(1); return -1; }
        if (key == L'\t') { focus = (focus + 1) % button_count; continue; }
        if (key == L'\n' || key == L'\r') { curs_set(1); return focus; }
        for (int button_index = 0; button_index < button_count; ++button_index)
            if (!buttons[button_index].empty() &&
                std::towlower(static_cast<unsigned char>(buttons[button_index][0])) == std::towlower(key)) {
                curs_set(1);
                return button_index;
            }
    }
}

std::optional<std::string> file_dialog(const Redraw& redraw, const std::string& title,
                                       const std::string& initial, bool with_list, FormatChoice* format,
                                       std::string* last_folder, const std::string& starting_folder) {
    // Opening an iterator checks readability as well as existence, without throwing.
    auto readable_folder = [](const fs::path& folder) {
        std::error_code error;
        fs::directory_iterator probe(folder, error);
        return !error;
    };
    fs::path dir = last_folder ? fs::path(*last_folder) : fs::current_path();
    if (!readable_folder(dir)) dir = starting_folder.empty() ? fs::current_path() : fs::path(starting_folder);
    // Keep the shared state current on navigation, including cancellation.
    auto remember_folder = [&] {
        if (last_folder) *last_folder = dir.string();
    };
    std::u32string name = from_utf8(initial);
    if (!initial.empty()) {
        const fs::path initial_path = fs::absolute(initial);
        if (readable_folder(initial_path.parent_path())) {
            dir = fs::absolute(initial_path.parent_path());
            name = from_utf8(initial_path.filename().string());
        }
    }
    // Without this, "../" would only strip the last name from a path such as
    // "start/../other", and could end up back in "start".
    dir = dir.lexically_normal();
    remember_folder();
    std::vector<std::string> entries;   // "../", "name/", "file"
    // Fills `entries` from the folder: "../" first, then folders, then files.
    auto refresh_list = [&] {
        entries.clear();
        std::vector<std::string> dirs, files;
        std::error_code error;
        for (const auto& entry : fs::directory_iterator(dir, error)) {
            std::string entry_name = entry.path().filename().string();
            if (entry_name.empty() || entry_name[0] == '.') continue;
            (entry.is_directory(error) ? dirs : files).push_back(entry.is_directory(error) ? entry_name + "/" : entry_name);
        }
        std::sort(dirs.begin(), dirs.end());
        std::sort(files.begin(), files.end());
        if (dir.has_parent_path() && dir != dir.root_path()) entries.push_back("../");
        entries.insert(entries.end(), dirs.begin(), dirs.end());
        entries.insert(entries.end(), files.begin(), files.end());
    };
    if (with_list) refresh_list();
    if (format && format->suggest && !name.empty()) format->chosen = format->suggest(to_utf8(name));

    // Focus stops in Tab order: the field, the list (Open), the format
    // choice (Save As), then OK and Cancel.
    int focus = 0;
    int selected = 0, scroll = 0;
    const int list_focus = with_list ? 1 : -1;
    const int format_focus = format ? (with_list ? 2 : 1) : -1;
    const int buttons_focus = 1 + (with_list ? 1 : 0) + (format ? 1 : 0);
    const int list_height = with_list ? std::max(std::min(LINES - 14, 10), 3) : 0;
    const int width = std::min(COLS, 64);
    const int format_row = with_list ? list_height + 7 : 5;
    const int height = (with_list ? list_height + 9 : 7) + (format ? 2 : 0);
    const int top = std::max((LINES - height) / 2, 0), left = std::max((COLS - width) / 2, 0);
    const int field_width = width - 16;
    bool format_set_by_hand = false;
    // Lets the name typed pick the format, until the user picks one.
    auto suggest = [&] {
        if (format && !format_set_by_hand && format->suggest) format->chosen = format->suggest(to_utf8(name));
    };

    // The full path of the name typed, or nothing if it is empty.
    auto result = [&]() -> std::optional<std::string> {
        std::string typed_name = to_utf8(name);
        if (typed_name.empty()) return std::nullopt;
        fs::path typed_path(typed_name);
        return (typed_path.is_absolute() ? typed_path : dir / typed_path).lexically_normal().string();
    };

    while (true) {
        redraw();
        box(top, left, height, width, DIALOG, title);
        attrset(attribute(DIALOG));
        text(top + 2, left + 2, "File name:");
        fill(top + 2, left + 13, 1, field_width, FIELD);
        attrset(attribute(FIELD));
        std::string shown = to_utf8(name);
        // Show the end of a name too long for the field.
        int overflow = width_of(shown) - (field_width - 1);
        if (overflow > 0) shown = to_utf8(name.substr(static_cast<size_t>(overflow)));
        text(top + 2, left + 13, shown, field_width);
        attrset(attribute(DIALOG));
        std::string folder_text = dir.string();
        if (width_of(folder_text) > width - 4)
            folder_text = "..." + folder_text.substr(folder_text.size() - static_cast<size_t>(width - 7));
        text(top + 3, left + 2, folder_text, width - 4);
        if (with_list) {
            text(top + 5, left + 2, "Files:");
            fill(top + 6, left + 2, list_height, width - 4, FIELD);
            if (selected < scroll) scroll = selected;
            if (selected >= scroll + list_height) scroll = selected - list_height + 1;
            for (int visible_row = 0; visible_row < list_height && scroll + visible_row < static_cast<int>(entries.size());
                 ++visible_row) {
                bool is_selected = scroll + visible_row == selected;
                attrset(!is_selected          ? attribute(FIELD)
                        : focus == list_focus ? attribute(BUTTON_SEL)
                                              : attribute(MENU));
                text(top + 6 + visible_row, left + 3, entries[static_cast<size_t>(scroll + visible_row)], width - 6);
            }
        }
        if (format) {
            attrset(attribute(DIALOG));
            text(top + format_row, left + 2, "Format:");
            int option_column = left + 11;
            for (int option_index = 0; option_index < static_cast<int>(format->options.size()); ++option_index) {
                bool is_chosen = option_index == format->chosen;
                attrset(is_chosen && focus == format_focus ? attribute(BUTTON_SEL) : attribute(DIALOG));
                std::string option_text = std::string(is_chosen ? "(\u2022) " : "( ) ") +
                                          format->options[static_cast<size_t>(option_index)];
                text(top + format_row, option_column, option_text);
                option_column += width_of(option_text) + 3;
            }
            attrset(attribute(DIALOG));
        }
        buttons_row(top + height - 2, left, width, {"OK", "Cancel"}, focus - buttons_focus);
        if (focus == 0) {
            curs_set(1);
            move(top + 2, left + 13 + std::min(static_cast<int>(name.size()), field_width - 1));
        } else {
            curs_set(0);
        }
        refresh();

        wint_t key = 0;
        int status = get_wch(&key);
        if (status == ERR) continue;
        const int stops = buttons_focus + 2;
        if (status != KEY_CODE_YES && key == kEsc) { curs_set(1); return std::nullopt; }
        if ((status != KEY_CODE_YES && key == L'\t') || (status == KEY_CODE_YES && key == KEY_BTAB)) {
            focus = (focus + (key == L'\t' ? 1 : stops - 1)) % stops;
            continue;
        }
        if (is_enter(status, key)) {
            if (focus == buttons_focus + 1) { curs_set(1); return std::nullopt; }   // Cancel
            if (focus == list_focus && !entries.empty()) {
                const std::string& entry = entries[static_cast<size_t>(selected)];
                if (entry.back() == '/') {
                    dir = (entry == "../" ? dir.parent_path() : dir / entry.substr(0, entry.size() - 1));
                    remember_folder();
                    refresh_list();
                    selected = scroll = 0;
                    continue;
                }
                name = from_utf8(entry);
            }
            // A folder typed into the field opens it in the list.
            fs::path typed = dir / fs::path(to_utf8(name));
            if (!name.empty() && readable_folder(typed)) {
                dir = typed.lexically_normal();
                name.clear();
                remember_folder();
                refresh_list();
                selected = scroll = 0;
                continue;
            }
            auto chosen_path = result();
            if (chosen_path) {
                const fs::path parent = fs::path(*chosen_path).parent_path();
                if (readable_folder(parent)) dir = parent;
                remember_folder();
                curs_set(1);
                return chosen_path;
            }
            beep();
            continue;
        }
        if (focus == 0) {
            if (is_backspace(status, key)) { if (!name.empty()) name.pop_back(); }
            else if (status != KEY_CODE_YES && key >= 32 && key != 127) name.push_back(static_cast<char32_t>(key));
            else if (status == KEY_CODE_YES && key == KEY_DOWN && with_list) focus = list_focus;
            suggest();
        } else if (focus == format_focus) {
            // Left, Right or Space switch the choice; it then stays as set.
            int option_count = static_cast<int>(format->options.size());
            if ((status == KEY_CODE_YES && (key == KEY_LEFT || key == KEY_RIGHT)) ||
                (status != KEY_CODE_YES && key == L' ')) {
                const int step = key == KEY_LEFT && status == KEY_CODE_YES ? option_count - 1 : 1;
                format->chosen = (format->chosen + step) % option_count;
                format_set_by_hand = true;
            }
        } else if (focus == list_focus && status == KEY_CODE_YES) {
            int entry_count = static_cast<int>(entries.size());
            if (key == KEY_UP && selected > 0) --selected;
            else if (key == KEY_DOWN && selected + 1 < entry_count) ++selected;
            else if (key == KEY_PPAGE) selected = std::max(selected - list_height, 0);
            else if (key == KEY_NPAGE) selected = std::min(selected + list_height, std::max(entry_count - 1, 0));
            if (entry_count > 0 && entries[static_cast<size_t>(selected)].back() != '/')
                name = from_utf8(entries[static_cast<size_t>(selected)]);
            suggest();
        } else if (focus >= buttons_focus && status == KEY_CODE_YES && (key == KEY_LEFT || key == KEY_RIGHT)) {
            focus = focus == buttons_focus ? buttons_focus + 1 : buttons_focus;
        }
    }
}

}  // namespace ep::ui
