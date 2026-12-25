// The Insert > Bookmark box.
#include "ui/tui_parts.hpp"

#include <algorithm>
#include <string>
#include <vector>

#include "core/utf8.hpp"

namespace ep::ui {

std::string bookmark_dialog(const Redraw& redraw, Editor& editor) {
    enum Stop { Name, List, Add, GoTo, Delete, Close, StopCount };
    const std::vector<std::string> buttons = {"&Add", "&Go To", "&Delete", "Close"};
    constexpr int height = 20, width = 62, visible = 8;
    constexpr int field_width = static_cast<int>(kLongestBookmarkName) + 2;
    auto bookmarks = editor.bookmarks();
    int stop = Name, selected = 0, first = 0;
    std::string name, problem;
    size_t name_cursor = 0;
    bool name_selected = false;     // the next letter replaces the whole name
    MouseButton capture;
    // The name in the field is what the buttons work on, so choosing in the list fills it in.
    const auto choose = [&](int entry) {
        const int count = static_cast<int>(bookmarks.size());
        if (!count) return;
        selected = std::clamp(entry, 0, count - 1);
        first = std::clamp(first, std::max(0, selected - visible + 1), selected);
        name = bookmarks[static_cast<size_t>(selected)].name;
        name_cursor = name.size();
        name_selected = true;
        problem.clear();
    };
    while (true) {
        redraw();
        const int top = std::max(0, (LINES - height) / 2), left = std::max(0, (COLS - width) / 2);
        const int count = static_cast<int>(bookmarks.size());
        const int field_left = left + 9, list_width = width - 6;
        const int list_top = top + 6;   // its edge takes the row above
        box(top, left, height, width, DIALOG, "Bookmark");
        draw_label(top + 2, left + 2, "&Name:", attribute(DIALOG));
        well(top + 2, field_left, 1, field_width);
        attrset(attribute(stop == Name && name_selected && !name.empty() ? BUTTON_SEL : FIELD));
        text(top + 2, field_left, name);
        draw_label(top + 4, left + 2, "&Bookmarks in this document:", attribute(DIALOG));
        well(list_top, left + 3, visible, list_width, count, first);
        for (int row = 0; row < visible && first + row < count; ++row) {
            const auto& bookmark = bookmarks[static_cast<size_t>(first + row)];
            attrset(attribute(stop == List && first + row == selected ? BUTTON_SEL : FIELD));
            mvhline(list_top + row, left + 3, ' ', list_width - 1);
            text(list_top + row, left + 4, bookmark.name, static_cast<int>(kLongestBookmarkName));
            // The words at the place tell bookmarks apart better than a page number.
            std::u32string words = editor.document()[bookmark.start.paragraph].substr(bookmark.start.offset, 20);
            for (auto& character : words) if (character < U' ') character = U' ';
            constexpr int words_column = static_cast<int>(kLongestBookmarkName) + 3;
            text(list_top + row, left + 3 + words_column, to_utf8(words), list_width - words_column - 1);
        }
        if (!count) {
            attrset(attribute(FIELD));
            text(list_top, left + 4, "None yet. Type a name and choose Add.");
        }
        attrset(attribute(DIALOG));
        text(top + height - 5, left + 2, problem, width - 4);
        // Enter adds from the name and goes to the place from the list.
        buttons_row(top + height - 3, left, width, buttons, stop - Add, -1, stop == List ? GoTo - Add : 0);
        hint_line(stop == List ? "Up/Down  Choose    Enter  Go To    Del  Delete    Esc  Close" :
                                 "Tab  Next    Enter  Add    Esc  Close");
        curs_set(stop == Name ? 1 : 0);
        if (stop == Name) move(top + 2, field_left + static_cast<int>(name_cursor));
        refresh();

        read_input:
        wint_t key = 0;
        int status = 0;
        auto input = read_dialog_key(status, key);
        std::vector<MouseRect> areas = {{top + 2, field_left, 1, field_width}, {list_top, left + 3, visible, list_width}};
        const auto button_places = button_areas(top + height - 3, left, width, buttons);
        areas.insert(areas.end(), button_places.begin(), button_places.end());
        int target = stop;
        std::optional<MouseEvent> pointer;
        const bool activated = !control_mouse(status, key, capture, areas, Add, target, &pointer);
        int pressed = -1;           // the button to carry out
        if (pointer) {
            if (pointer->kind == MouseKind::WheelUp || pointer->kind == MouseKind::WheelDown) {
                first = std::clamp(first + (pointer->kind == MouseKind::WheelUp ? -3 : 3), 0, std::max(0, count - visible));
                continue;
            }
            const int entry = first + pointer->row - list_top;
            const bool on_entry = areas[List].contains(pointer->row, pointer->column) && entry < count;
            if (pointer->kind == MouseKind::Press && pointer->button == 1 && on_entry) {
                stop = List;
                choose(entry);
                if (!pointer->double_click) continue;
                pressed = GoTo;
            } else {
                if (!activated) goto read_input;
                stop = target;
                if (stop == Name) {
                    name_cursor = std::min(name.size(), static_cast<size_t>(std::max(0, pointer->column - field_left)));
                    name_selected = false;
                }
                if (stop < Add) continue;
                pressed = stop;
            }
        } else if (!activated) goto read_input;
        if (status == ERR || (status == KEY_CODE_YES && key == KEY_RESIZE)) continue;

        const auto action = dialog_action(input, stop == Name, stop >= Add);
        if (pressed < 0) {
            if (action == DialogAction::Cancel) return {};
            if (action == DialogAction::Next || action == DialogAction::Previous) {
                stop = (stop + (action == DialogAction::Next ? 1 : StopCount - 1)) % StopCount;
                if (stop == Name) name_selected = true;
                if (stop == List && count) choose(selected);
                continue;
            }
            if (action == DialogAction::Accept) pressed = stop == Name ? Add : stop == List ? GoTo : stop;
            if (action == DialogAction::Shortcut) {
                const auto letter = static_cast<wchar_t>(shortcut_lower(key));
                if (letter == L'n') { stop = Name; name_selected = true; }
                if (letter == L'b') { stop = List; choose(selected); }
                for (int button = 0; button < static_cast<int>(buttons.size()); ++button)
                    if (hot_letter(buttons[static_cast<size_t>(button)]) == letter) pressed = stop = Add + button;
                if (pressed < 0) continue;
            }
        }
        if (pressed < 0 && stop == List && status == KEY_CODE_YES) {
            if (key == KEY_UP) choose(selected - 1);
            else if (key == KEY_DOWN) choose(selected + 1);
            else if (key == KEY_PPAGE) choose(selected - visible);
            else if (key == KEY_NPAGE) choose(selected + visible);
            else if (key == KEY_HOME) choose(0);
            else if (key == KEY_END) choose(count - 1);
            else if (key == KEY_DC && count) pressed = Delete;
        }
        if (pressed < 0 && stop >= Add && status == KEY_CODE_YES) {
            constexpr int button_count = StopCount - Add;
            if (key == KEY_LEFT) stop = Add + (stop - Add + button_count - 1) % button_count;
            if (key == KEY_RIGHT) stop = Add + (stop - Add + 1) % button_count;
        }
        if (pressed >= Add) {
            if (pressed == Close) return {};
            if (pressed == Add) {
                problem = bookmark_name_problem(name);
                if (problem.empty()) return editor.set_bookmark(name) ? "Moved bookmark " + name + " here" : "Added bookmark " + name;
                stop = Name;
                continue;
            }
            const auto found = std::find_if(bookmarks.begin(), bookmarks.end(),
                                            [&](const Bookmark& bookmark) { return same_bookmark_name(bookmark.name, name); });
            if (found == bookmarks.end()) {
                problem = name.empty() ? "Choose a bookmark first." : "There is no bookmark with this name.";
                continue;
            }
            if (pressed == GoTo) {
                editor.go_to_bookmark(found->name);
                return "Bookmark " + found->name;
            }
            editor.delete_bookmark(found->name);
            bookmarks = editor.bookmarks();
            name.clear();
            name_cursor = 0;
            if (stop == List) choose(selected);
            else first = std::clamp(first, 0, std::max(0, static_cast<int>(bookmarks.size()) - visible));
            continue;
        }
        if (stop != Name || input.alt) continue;
        if (status == KEY_CODE_YES && key != KEY_BACKSPACE) {
            if (key == KEY_DOWN) { stop = List; choose(selected); continue; }
            if (key == KEY_LEFT && name_cursor) --name_cursor;
            if (key == KEY_RIGHT && name_cursor < name.size()) ++name_cursor;
            if (key == KEY_HOME) name_cursor = 0;
            if (key == KEY_END) name_cursor = name.size();
            if (key == KEY_DC) {
                if (name_selected) { name.clear(); name_cursor = 0; }
                else name.erase(name_cursor, 1);
            }
            name_selected = false;
            continue;
        }
        problem.clear();
        if (is_backspace(status, key)) {
            if (name_selected) { name.clear(); name_cursor = 0; }
            else if (name_cursor) name.erase(--name_cursor, 1);
            name_selected = false;
        } else if (status == OK && key > ' ' && key < 127) {
            if (name_selected) { name.clear(); name_cursor = 0; }
            name_selected = false;
            if (name.size() < kLongestBookmarkName) name.insert(name_cursor++, 1, static_cast<char>(key));
            else beep();
        } else if (status == OK && key == ' ') {
            problem = "A name can't have spaces. Use _ instead.";
        }
    }
}

}  // namespace ep::ui
