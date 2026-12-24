// The menu bar and its pull-down menus.
#include "ui/tui_parts.hpp"

#include <algorithm>
#include <string>
#include <vector>

#include "core/utf8.hpp"

namespace ep::ui {

int MenuBar::column_of(int menu, int columns) const {
    if (!columns) columns = COLS;
    // Help sits at the right-hand end, as in Word; the rest from the left.
    // At 44 columns a single gap keeps every title, including Help, visible.
    int title_width = 0;
    for (const auto& entry : menus_) title_width += width_of(strip_ampersand(entry.title));
    const bool compact = title_width + static_cast<int>(menus_.size()) * 2 > columns;
    const int gap = compact ? 1 : 3;
    int column = compact ? 0 : 2;
    for (int menu_index = 0; menu_index < menu; ++menu_index)
        column += width_of(strip_ampersand(menus_[menu_index].title)) + gap;
    if (menu == static_cast<int>(menus_.size()) - 1 && strip_ampersand(menus_[menu].title) == "Help")
        column = std::max(column, columns - width_of("Help") - 2);   // at the right end when there is room
    return column;
}

void MenuBar::draw(int highlighted) const {
    fill(0, 0, 1, COLS, MENU);
    for (int menu_index = 0; menu_index < static_cast<int>(menus_.size()); ++menu_index) {
        int column = column_of(menu_index);
        int base_attribute = menu_index == highlighted ? attribute(MENU_SEL) : attribute(MENU);
        if (menu_index == highlighted) {
            attrset(base_attribute);
            if (column > 0) mvaddch(0, column - 1, ' ');
            const int after_title = column + width_of(strip_ampersand(menus_[menu_index].title));
            if (after_title < COLS) mvaddch(0, after_title, ' ');
        }
        draw_label(0, column, menus_[menu_index].title, base_attribute);
    }
}

MouseRect MenuBar::items_area(int menu, int columns) const {
    if (!columns) columns = COLS;
    const auto& items = menus_[menu].items;
    int width = 0;
    for (const auto& menu_item : items) width = std::max(width, width_of(strip_ampersand(menu_item.label)) +
        (menu_item.shortcut.empty() ? 0 : width_of(menu_item.shortcut) + 3));
    // Reserve both borders, padding, and a separate cell for the toggle mark.
    width += 6;
    const int left = std::min(std::max(column_of(menu, columns) - 1, 0), std::max(columns - width, 0));
    return {1,left,static_cast<int>(items.size()),width};
}

int MenuBar::menu_at(int row, int column, int columns) const {
    if (row != 0) return -1;
    for (int menu = 0; menu < static_cast<int>(menus_.size()); ++menu) {
        const MouseRect area{0, column_of(menu, columns), 1, width_of(strip_ampersand(menus_[menu].title))};
        if (area.contains(row, column)) return menu;
    }
    return -1;
}

int MenuBar::menu_for_key(wchar_t letter) const {
    letter = static_cast<wchar_t>(shortcut_lower(static_cast<wint_t>(letter)));
    for (int menu_index = 0; menu_index < static_cast<int>(menus_.size()); ++menu_index)
        if (hot_letter(menus_[menu_index].title) == letter) return menu_index;
    return -1;
}

int MenuBar::run(int start, const std::function<void()>& redraw, const std::function<void(const std::string&)>& help, bool held) {
    int current = start < 0 ? 0 : start;
    bool open = start >= 0;
    int menu_count = static_cast<int>(menus_.size());
    while (true) {
        if (open) {
            int item = -1, menu_step = 0;
            int chosen = pull_down(current, item, redraw, help, menu_step, held);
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
        if (status == KEY_CODE_YES && key == KEY_MOUSE) {
            const auto event = read_mouse();
            if (!event || event->button != 1) continue;
            const int menu = menu_at(event->row, event->column);
            if (event->kind == MouseKind::Press) {
                if (menu < 0) return 0;
                current = menu; open = true; held = true;
            }
            continue;
        }
        if (status == KEY_CODE_YES) {
            if (key == KEY_LEFT) current = (current + menu_count - 1) % menu_count;
            else if (key == KEY_RIGHT) current = (current + 1) % menu_count;
            else if (key == KEY_DOWN || key == KEY_ENTER) open = true;
            else if (key == KEY_F(10)) return 0; // The key that opened the menus closes them too.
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
                       const std::function<void(const std::string&)>& help, int& menu_step, bool& held) {
    const auto& items = menus_[menu].items;
    int count = static_cast<int>(items.size());
    const auto area = items_area(menu);
    const int width = area.width, left = area.left;
    // The next item up (step -1) or down (step 1), going round and skipping separators.
    auto next_item = [&](int start_item, int step) {
        for (int steps_tried = 1; steps_tried <= count; ++steps_tried) {
            int candidate = ((start_item + step * steps_tried) % count + count) % count;
            if (items[candidate].command != 0) return candidate;
        }
        return start_item;
    };
    if (item < 0) item = next_item(-1, 1);
    // Nothing behind an open menu changes, so it is drawn once and only the
    // items follow the keys.
    redraw();
    draw(menu);
    box(1, left, count + 1, width, MENU);
    while (true) {
        for (int item_index = 0; item_index < count; ++item_index) {
            int row = 1 + item_index;
            if (items[item_index].command == 0) {
                attrset(edge_attribute(EDGE_DARK, MENU));
                for (int column = 1; column < width-1; ++column) text(row, left+column, "─");
                continue;
            }
            int base_attribute = item_index == item ? attribute(MENU_SEL) : attribute(MENU);
            // A grey ink shows on every terminal; some ignore the dim attribute.
            if (!items[item_index].enabled)
                base_attribute = item_index == item ? base_attribute | A_DIM : tinted(Tint::MenuSoft, MENU) | A_DIM;
            attrset(base_attribute);
            mvhline(row, left, ' ', width);
            if (items[item_index].checked) text(row, left + 2, symbol(Symbol::MenuMark));
            // A command that can't be chosen has no letter to press.
            if (items[item_index].enabled) draw_label(row, left + 4, items[item_index].label, base_attribute);
            else text(row, left + 4, strip_ampersand(items[item_index].label));
            attrset(base_attribute);
            text(row, left + width - 2 - width_of(items[item_index].shortcut), items[item_index].shortcut);
        }
        help(items[item].enabled ? items[item].help : items[item].help + " (" + items[item].why_disabled + ")");
        refresh();
        read_input:
        wint_t key = 0;
        int status = get_wch(&key);
        if (status == ERR) continue;
        if (status == KEY_CODE_YES && key == KEY_MOUSE) {
            const auto event = read_mouse();
            if (!event || event->button != 1) goto read_input;
            const int previous_item = item;
            const int title = menu_at(event->row, event->column);
            if (title >= 0) {
                if (event->kind == MouseKind::Press) held = true;
                if (event->kind == MouseKind::Release) held = false;
                if (title != menu && (held || event->kind == MouseKind::Press)) {
                    menu_step = title - menu; return 0;
                }
                goto read_input;
            }
            const int pointed = area.contains(event->row, event->column) ? event->row - 1 : -1;
            if (event->kind == MouseKind::Press) {
                if (pointed < 0) return 0;
                held = true;
            }
            if (held && pointed >= 0 && items[pointed].command) item = pointed;
            if (event->kind == MouseKind::Release) {
                const bool choose = held && pointed >= 0 && items[pointed].command && items[pointed].enabled;
                held = false;
                if (choose) return items[pointed].command;
                if (pointed < 0) return 0;
            }
            if (item == previous_item || mouse_input_waiting()) goto read_input;
            continue;
        }
        if (status == KEY_CODE_YES) {
            if (key == KEY_UP) item = next_item(item, -1);
            else if (key == KEY_DOWN) item = next_item(item, 1);
            else if (key == KEY_LEFT) { menu_step = -1; return 0; }
            else if (key == KEY_RIGHT) { menu_step = 1; return 0; }
            else if (key == KEY_ENTER && items[item].enabled) return items[item].command;
            else if (key == KEY_F(10)) return 0;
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
                hot_letter(items[item_index].label) == static_cast<wchar_t>(shortcut_lower(key))) {
                if (items[item_index].enabled) return items[item_index].command;
                item = item_index;
                beep();
            }
    }
}

}  // namespace ep::ui
