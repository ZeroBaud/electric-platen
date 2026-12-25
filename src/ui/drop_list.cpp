// The list that drops from a field, such as the ribbon's font size.
#include "ui/tui_parts.hpp"

#include <algorithm>
#include <string>

#include "core/utf8.hpp"

namespace ep::ui {

DropPlace drop_place(const MouseRect& field, int entries, int longest_entry, int lines, int columns) {
    // The bottom line of the screen keeps the hints. The list has a bottom edge but no top one.
    const int space_below = lines - 1 - (field.top + 1) - 1;
    const int space_above = field.top - 1;
    const bool below = entries <= space_below || space_below >= space_above;
    DropPlace place;
    place.visible = std::max(1, std::min(entries, below ? space_below : space_above));
    constexpr int margins = 6;   // an edge, a blank and the scroll arrows' column at both sides
    place.box.width = std::min(columns, std::max(field.width, longest_entry + margins));
    place.box.height = place.visible + 1;
    place.box.left = std::clamp(field.left, 0, std::max(0, columns - place.box.width));
    place.box.top = below ? field.top + 1 : field.top - place.box.height;
    return place;
}

std::optional<DropChoice> drop_list(const MouseRect& field, const std::vector<std::string>& entries, int chosen,
                                    const TypedCheck& typed_check) {
    const int count = static_cast<int>(entries.size());
    if (!count) return std::nullopt;
    int longest = 0;
    for (const auto& entry : entries) longest = std::max(longest, width_of(entry));
    const auto place = drop_place(field, count, longest, LINES, COLS);
    const MouseRect rows{place.box.top, place.box.left, place.visible, place.box.width};
    int selected = std::clamp(chosen, 0, count - 1);
    int first = std::clamp(selected - place.visible / 2, 0, count - place.visible);
    std::string typed;      // replaces the list's choice while it isn't empty
    bool pressed = false;   // the mouse button went down in the list
    const auto show_selected = [&] { first = std::clamp(first, selected - place.visible + 1, selected); };
    const auto pick = [&]() -> std::optional<DropChoice> {
        if (typed.empty()) return DropChoice{selected, ""};
        if (typed_check(typed)) return DropChoice{-1, typed};
        beep();
        return std::nullopt;
    };

    // A list above its field has no shadow, which would fall over the field and its label.
    if (place.box.top > field.top) box(place.box.top, place.box.left, place.box.height, place.box.width, MENU);
    else fill(place.box.top, place.box.left, place.box.height, place.box.width, MENU);
    hint_line(typed_check ? "Up/Down  Choose    Enter  Use it    Esc  Cancel    Or type it" :
                            "Up/Down  Choose    Enter  Use it    Esc  Cancel");
    while (true) {
        // The field shows what Enter would use.
        fill(field.top, field.left, 1, field.width, FIELD);
        attrset(attribute(FIELD));
        text(field.top, field.left + 1, typed.empty() ? entries[static_cast<size_t>(selected)] : typed, field.width - 3);
        text(field.top, field.left + field.width - 1, "▼");
        for (int row = 0; row < place.visible; ++row) {
            const int entry = first + row;
            attrset(attribute(entry == selected && typed.empty() ? MENU_SEL : MENU));
            mvhline(rows.top + row, rows.left, ' ', rows.width);
            text(rows.top + row, rows.left + 2, entries[static_cast<size_t>(entry)], rows.width - 5);
            // Arrows tell that there is more above or below.
            if (row == 0 && first > 0) text(rows.top + row, rows.left + rows.width - 2, "↑");
            if (row == place.visible - 1 && first + place.visible < count)
                text(rows.top + row, rows.left + rows.width - 2, "↓");
        }
        attrset(A_NORMAL);
        curs_set(typed.empty() ? 0 : 1);
        if (!typed.empty()) move(field.top, field.left + 1 + static_cast<int>(typed.size()));
        refresh();

        wint_t key = 0;
        int status = 0;
        const auto input = read_dialog_key(status, key);
        if (status == ERR) continue;
        if (status == KEY_CODE_YES && key == KEY_MOUSE) {
            const auto event = read_mouse();
            if (!event) continue;
            if (event->kind == MouseKind::WheelUp || event->kind == MouseKind::WheelDown) {
                first = std::clamp(first + (event->kind == MouseKind::WheelUp ? -3 : 3), 0, count - place.visible);
                continue;
            }
            if (event->button != 1) continue;
            const bool inside = rows.contains(event->row, event->column);
            if (event->kind == MouseKind::Press) {
                if (!inside) return std::nullopt;
                pressed = true;
            }
            // The button may have gone down on the field and been dragged into the list.
            if (event->kind == MouseKind::Move && inside) pressed = true;
            if (pressed && inside) {
                typed.clear();
                selected = first + event->row - rows.top;
            }
            if (event->kind == MouseKind::Release) {
                if (pressed && inside) return DropChoice{selected, ""};
                pressed = false;
            }
            continue;
        }
        if (input.key == DialogKey::Escape) return std::nullopt;
        if (status == KEY_CODE_YES && key == KEY_RESIZE) return std::nullopt;   // the field has moved
        if (input.key == DialogKey::Enter || input.key == DialogKey::Next ||
            (input.key == DialogKey::Space && typed.empty())) {
            if (auto choice = pick()) return choice;
            continue;
        }
        if (is_backspace(status, key)) {
            if (!typed.empty()) typed.pop_back();
            continue;
        }
        if (status == KEY_CODE_YES) {
            const int before = selected;
            if (key == KEY_UP) --selected;
            else if (key == KEY_DOWN) ++selected;
            else if (key == KEY_PPAGE) selected -= place.visible;
            else if (key == KEY_NPAGE) selected += place.visible;
            else if (key == KEY_HOME) selected = 0;
            else if (key == KEY_END) selected = count - 1;
            else continue;
            selected = std::clamp(selected, 0, count - 1);
            if (selected != before || !typed.empty()) typed.clear();
            show_selected();
            continue;
        }
        if (input.alt || key < 32 || key > 126) continue;
        if (typed_check) {
            constexpr size_t longest_number = 5;   // 127.5
            if ((key >= L'0' && key <= L'9') || key == L'.') {
                if (typed.size() < longest_number) typed.push_back(static_cast<char>(key));
            } else beep();
        } else {
            selected = next_initial(entries, selected, static_cast<char>(key));
            show_selected();
        }
    }
}

}  // namespace ep::ui
