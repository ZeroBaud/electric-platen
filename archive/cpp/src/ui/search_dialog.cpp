// The Search and Replace box.
#include "ui/tui_parts.hpp"

#include <algorithm>
#include <string>
#include <vector>

#include "core/utf8.hpp"

namespace ep::ui {

// Keep a compact form near the bottom, leaving document text visible above it.
void search_dialog(const Redraw& redraw, Editor& editor, bool replacing,
                   const std::function<void(const std::string&)>& message) {
    // Replace has no direction to choose, so it always works towards the end.
    if (replacing) editor.search.up = false;
    int focus = 0;
    MouseButton capture; // Matching releases trigger the shared control policy.
    bool field_selected = true;
    size_t field_cursor = editor.search.text.size();
    const int field_count = replacing ? 2 : 1;
    const int button_start = field_count + (replacing ? 2 : 3);
    const std::vector<std::string> buttons = replacing ?
        std::vector<std::string>{"&Find Next", "&Replace", "Replace &All", "Cancel"} :
        std::vector<std::string>{"&Find Next", "Cancel"};
    const int stops = button_start + static_cast<int>(buttons.size());
    const std::vector<std::string> labels = replacing ?
        std::vector<std::string>{"&Text to find", "Replace &with", "Match &case", "Whole w&ord"} :
        std::vector<std::string>{"&Text to find", "Match &case", "Whole w&ord", "&Direction"};
    const int width = 76, height = field_count * 3 + 9;
    int top = 0, left = 0;
    // Typing changes nothing behind the box, so the page is drawn only when it may have changed.
    bool page_changed = true;
    bool only_text = false; // The last key changed nothing but the text in the field being typed in.
    while (true) {
        if (page_changed) {
            redraw();
            // Put the box opposite the found text where the small screen permits it.
            top = getcury(stdscr) > LINES / 2 ? 2 : LINES - height - 2;
            left = (COLS - width) / 2;
            box(top, left, height, width, DIALOG, replacing ? "Replace" : "Search");
            page_changed = false;
        }
        // The part of a long text to find or replacement that fits beside its label at 80 columns.
        constexpr size_t kVisibleFieldCharacters = 48;
        const int field_left = left + 17;   // just past "Replace with: ", so both fields line up
        std::vector<MouseRect> areas(static_cast<size_t>(stops));
        size_t first_visible = 0;           // scrolls the field in use, to keep the cursor in sight
        for (int control = 0; control < button_start; ++control) {
            const int row = top + 2 + (control < field_count ? control * 3 : field_count * 3 + control-field_count);
            areas[control] = {row, control < field_count ? field_left : left+2, 1, control < field_count ? static_cast<int>(kVisibleFieldCharacters) : width-4};
            const bool focused = control == focus;
            if (only_text && !focused) continue;
            if (control < field_count) {
                const auto& value = control == 0 ? editor.search.text : editor.search.replacement;
                size_t first = 0;
                if (focused) {
                    const size_t cursor = field_selected ? value.size() : std::min(field_cursor, value.size());
                    if (cursor >= kVisibleFieldCharacters) first = cursor - kVisibleFieldCharacters + 1;
                    first_visible = first;
                }
                attrset(attribute(FIELD));
                if (only_text) mvhline(row, field_left, ' ', static_cast<int>(kVisibleFieldCharacters));
                else {
                    draw_label(row, left + 2, labels[control] + ":", attribute(DIALOG));
                    well(row, field_left, 1, static_cast<int>(kVisibleFieldCharacters));
                    attrset(attribute(FIELD));
                }
                // Text that the next key will replace is shown highlighted, as in other programs.
                if (focused && field_selected && !value.empty()) attrset(attribute(BUTTON_SEL));
                text(row, field_left, to_utf8(value.substr(first, kVisibleFieldCharacters)));
            } else {
                std::string label = labels[control];
                if (control == field_count) label = (editor.search.match_case ? "[X] " : "[ ] ") + label;
                else if (control == field_count + 1) label = (editor.search.whole_word ? "[X] " : "[ ] ") + label;
                else label += editor.search.up ? ": Up" : ": Down";
                draw_label(row, left + 2, label, attribute(focused ? BUTTON_SEL : DIALOG));
            }
        }
        if (!only_text) buttons_row(top + height - 3, left, width, buttons, focus - button_start);
        only_text = false;
        curs_set(focus < field_count ? 1 : 0);
        if (focus < field_count) {
            const auto& value = focus == 0 ? editor.search.text : editor.search.replacement;
            const size_t cursor = field_selected ? value.size() : std::min(field_cursor, value.size());
            move(top + 2 + focus * 3, field_left + static_cast<int>(cursor - first_visible));
        }
        refresh();
        read_input:
        int status = 0;
        wint_t key = 0;
        auto input = read_dialog_key(status, key);
        const auto button_bounds = button_areas(top+height-3, left, width, buttons);
        std::copy(button_bounds.begin(), button_bounds.end(), areas.begin()+button_start);
        std::optional<MouseEvent> pointer;
        const int old_focus = focus;
        if (control_mouse(status, key, capture, areas, button_start, focus, &pointer)) goto read_input;
        if (pointer && focus < field_count) {
            const auto& value = focus == 0 ? editor.search.text : editor.search.replacement;
            field_cursor = std::min(value.size(), (old_focus == focus ? first_visible : 0) +
                static_cast<size_t>(pointer->column-field_left));
            field_selected = false;
            continue;
        }
        if (status == OK && key == L'\n') input.key = DialogKey::Enter;
        const auto action = dialog_action(input, focus < field_count, focus >= button_start);
        if (status == KEY_CODE_YES && key == KEY_RESIZE) { page_changed = true; continue; }
        if (action == DialogAction::Cancel) return;
        if (action == DialogAction::Next) { focus = (focus + 1) % stops; field_selected = true; continue; }
        if (action == DialogAction::Previous) { focus = (focus + stops - 1) % stops; field_selected = true; continue; }
        if (action == DialogAction::Shortcut) {
            bool handled = false;
            for (int control = 0; control < button_start; ++control)
                if (hot_letter(labels[control]) == static_cast<wchar_t>(shortcut_lower(key))) {
                    focus = control; handled = true;
                }
            for (int button = 0; button < static_cast<int>(buttons.size()); ++button)
                if (hot_letter(buttons[button]) == static_cast<wchar_t>(shortcut_lower(key))) {
                    focus = button_start + button; handled = true;
                }
            if (!handled || focus < field_count) continue;
        }
        if (action == DialogAction::Accept || (action == DialogAction::Shortcut && focus >= button_start)) {
            const int button = focus >= button_start ? focus - button_start : 0;
            if (button == static_cast<int>(buttons.size()) - 1) return;
            page_changed = true;
            if (replacing && button == 2) {
                const size_t replaced = editor.replace_all();
                message(std::to_string(replaced) + (replaced == 1 ? " replacement" : " replacements"));
                continue;
            }
            if (replacing && button == 1) editor.replace();
            bool wrapped = false;
            if (!editor.find_next(wrapped)) message("Text not found");
            else if (wrapped) message("Search continued from the other end");
            if (!replacing) return;
            continue;
        }
        if (focus < field_count && !input.alt) {
            only_text = true;
            auto& value = focus == 0 ? editor.search.text : editor.search.replacement;
            if (field_selected) field_cursor = value.size();
            field_cursor = std::min(field_cursor, value.size());
            if (status == KEY_CODE_YES) {
                if (key == KEY_LEFT && field_cursor) --field_cursor;
                if (key == KEY_RIGHT && field_cursor < value.size()) ++field_cursor;
                if (key == KEY_HOME) field_cursor = 0;
                if (key == KEY_END) field_cursor = value.size();
                if (key == KEY_DC) {
                    if (field_selected) value.clear();
                    else if (field_cursor < value.size()) value.erase(field_cursor, 1);
                }
                if (key != KEY_BACKSPACE) { field_selected = false; continue; }
            }
            if (status == OK && key == 1) { field_selected = true; continue; }
            if (is_backspace(status, key)) {
                if (field_selected) value.clear();
                else if (field_cursor) value.erase(--field_cursor, 1);
                field_selected = false;
            } else if (status == OK && key >= 32 && encode_char(static_cast<char32_t>(key), 437)) {
                if (field_selected) { value.clear(); field_cursor = 0; }
                field_selected = false;
                value.insert(field_cursor++, 1, static_cast<char32_t>(key));
            }
        } else if (focus < button_start && (key == ' ' || action == DialogAction::Shortcut ||
                   (status == KEY_CODE_YES && (key == KEY_LEFT || key == KEY_RIGHT)))) {
            if (focus == field_count) editor.search.match_case = !editor.search.match_case;
            else if (focus == field_count + 1) editor.search.whole_word = !editor.search.whole_word;
            else if (!replacing) editor.search.up = !editor.search.up;
        } else if (focus >= button_start && status == KEY_CODE_YES) {
            if (key == KEY_LEFT) focus = button_start + (focus - button_start + buttons.size() - 1) % buttons.size();
            if (key == KEY_RIGHT) focus = button_start + (focus - button_start + 1) % buttons.size();
        }
    }
}

}  // namespace ep::ui
