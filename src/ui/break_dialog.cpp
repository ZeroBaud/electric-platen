// The Insert > Break box.
#include "ui/tui_parts.hpp"

#include <algorithm>
#include <string>
#include <vector>

namespace ep::ui {

std::optional<BreakKind> break_dialog(const Redraw& redraw) {
    // One choice out of six, so a letter and Enter do it. Rows leave room for the headings.
    struct Choice { const char* label; BreakKind kind; int row; };
    const std::vector<Choice> choices = {
        {"&Page", BreakKind::Page, 2}, {"&Column", BreakKind::Column, 3},
        {"&Next page", BreakKind::NextPage, 6}, {"&Same page", BreakKind::SamePage, 7},
        {"&Even page", BreakKind::EvenPage, 8}, {"&Odd page", BreakKind::OddPage, 9},
    };
    const int count = static_cast<int>(choices.size());
    // Tab goes round the choices as one stop, then OK and Cancel.
    enum Stop { List, Ok, Cancel };
    int stop = List, chosen = 0;
    MouseButton capture;
    const std::vector<std::string> buttons = {"OK", "Cancel"};
    while (true) {
        redraw();
        constexpr int height = 14, width = 42;
        const int top = std::max(0, (LINES - height) / 2), left = std::max(0, (COLS - width) / 2);
        box(top, left, height, width, DIALOG, "Break");
        attrset(attribute(DIALOG) | A_BOLD);
        text(top + 1, left + 2, "Start a new");
        text(top + 5, left + 2, "Start a new section on the");
        std::vector<MouseRect> areas;
        for (int choice = 0; choice < count; ++choice) {
            const int row = top + choices[choice].row;
            const int look = attribute(choice == chosen && stop == List ? BUTTON_SEL : DIALOG);
            areas.push_back({row, left + 3, 1, width - 6});
            attrset(look);
            mvhline(row, left + 3, ' ', 18);
            text(row, left + 4, symbol(choice == chosen ? Symbol::RadioOn : Symbol::RadioOff));
            draw_label(row, left + 6, choices[choice].label, look);
        }
        buttons_row(top + height - 3, left, width, buttons, stop - Ok);
        hint_line("Up/Down  Choose    Enter  Insert    Esc  Cancel");
        curs_set(0);
        refresh();

        read_input:
        wint_t key = 0;
        int status = 0;
        auto input = read_dialog_key(status, key);
        auto targets = areas;
        const auto button_places = button_areas(top + height - 3, left, width, buttons);
        targets.insert(targets.end(), button_places.begin(), button_places.end());
        const bool mouse = status == KEY_CODE_YES && key == KEY_MOUSE;
        int target = 0;
        if (control_mouse(status, key, capture, targets, count, target)) goto read_input;
        if (mouse) {
            if (target < count) { chosen = target; stop = List; continue; }
            stop = target - count + Ok;
            input.key = DialogKey::Enter;
        }
        if (status == ERR) continue;
        const auto action = dialog_action(input, false, stop != List);
        if (action == DialogAction::Cancel) return std::nullopt;
        if (action == DialogAction::Accept) {
            if (stop == Cancel) return std::nullopt;
            return choices[chosen].kind;
        }
        if (action == DialogAction::Shortcut) {
            for (int choice = 0; choice < count; ++choice)
                if (hot_letter(choices[choice].label) == static_cast<wchar_t>(shortcut_lower(key))) { chosen = choice; stop = List; }
            continue;
        }
        if (action == DialogAction::Next) stop = (stop + 1) % 3;
        else if (action == DialogAction::Previous) stop = (stop + 2) % 3;
        else if (status == KEY_CODE_YES && (key == KEY_UP || key == KEY_LEFT || key == KEY_DOWN || key == KEY_RIGHT)) {
            const bool back = key == KEY_UP || key == KEY_LEFT;
            if (stop == List) chosen = (chosen + (back ? count - 1 : 1)) % count;
            else stop = stop == Ok ? Cancel : Ok;
        }
    }
}

}  // namespace ep::ui
