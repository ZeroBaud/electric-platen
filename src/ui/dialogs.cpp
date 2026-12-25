// Reading dialog keys, and the general boxes: questions, forms and Preferences.
#include "ui/tui_parts.hpp"

#include <algorithm>
#include <string>
#include <vector>

#include "core/utf8.hpp"

namespace ep::ui {

// A dialog ignores outside clicks and turns released controls into its existing keys.
bool control_mouse(int& status, wint_t& key, MouseButton& capture,
                   const std::vector<MouseRect>& areas, int buttons_begin, int& focus,
                   std::optional<MouseEvent>* pointer) {
    if (status != KEY_CODE_YES || key != KEY_MOUSE) return false;
    auto event = read_mouse();
    if (pointer) *pointer = event;
    if (!event) return true;
    int hit = -1;
    for (size_t control = 0; control < areas.size(); ++control)
        if (areas[control].contains(event->row, event->column)) hit = static_cast<int>(control);
    const int activated = capture.update(*event, hit);
    if (activated < 0) return true;
    focus = activated;
    status = OK;
    key = activated >= buttons_begin ? L'\n' : L' ';
    return false;
}

// After an Esc: a letter that follows at once means Alt+letter. Returns it,
// or 0 for Esc on its own.
wchar_t alt_letter() {
    timeout(50);
    wint_t next_key = 0;
    int status = get_wch(&next_key);
    timeout(-1);
    // A pointer report after Escape belongs to the next screen, not an Alt prefix.
    if (status == KEY_CODE_YES) ungetch(static_cast<int>(next_key));
    return status == OK ? static_cast<wchar_t>(next_key) : 0;
}

// Decode terminal Esc prefixes here; native ports can replace this one adapter.
DialogInput read_dialog_key(int& status, wint_t& key) {
    // F10, or a tap of Alt on DOS, is for the menus and means nothing here.
    do status = get_wch(&key); while (status == KEY_CODE_YES && key == KEY_F(10));
    DialogInput input;
    if (status == OK && key == kEsc) {
        key = alt_letter();
        if (!key) { input.key = DialogKey::Escape; return input; }
        input.alt = true;
    }
    if (status == OK && key == L'\t') input.key = DialogKey::Next;
    else if (status == KEY_CODE_YES && key == KEY_BTAB) input.key = DialogKey::Previous;
    else if ((status == KEY_CODE_YES && key == KEY_ENTER) ||
             (status == OK && (key == L'\n' || key == L'\r'))) input.key = DialogKey::Enter;
    else if (status == OK && key == L' ') input.key = DialogKey::Space;
    else if (status == OK && shortcut_alpha(key)) input.key = DialogKey::Letter;
    input.letter = static_cast<wchar_t>(key);
    return input;
}

// Recognise the terminal and curses forms of Backspace.
bool is_backspace(int status, wint_t key) {
    return (status == KEY_CODE_YES && key == KEY_BACKSPACE) || (status != KEY_CODE_YES && (key == 127 || key == 8));
}

bool choice_dialog(const Redraw& redraw, const std::string& title, std::vector<ChoiceRow>& rows) {
    // Tab order: the rows, then OK, then Cancel.
    const int row_count = static_cast<int>(rows.size());
    const int ok_focus = row_count;
    const int cancel_focus = row_count + 1;
    const int focus_stops = row_count + 2;
    int focus = 0;
    MouseButton capture;
    std::vector<std::string> plain_labels;
    for (const auto& row : rows) plain_labels.push_back(row.label);
    const auto labels = choice_labels(plain_labels);
    while (true) {
        redraw();
        const int width = std::min(COLS - 2, 64);
        const int visible_rows = std::max(1, std::min(row_count, LINES - 8));
        const int height = visible_rows + 6;   // title, blank lines, buttons and lower edge
        const int top = std::max(0, (LINES - height) / 2);
        const int left = std::max(0, (COLS - width) / 2);
        box(top, left, height, width, DIALOG, title);

        std::vector<MouseRect> areas(static_cast<size_t>(focus_stops));
        // Scroll just far enough to keep the focused row in view.
        const int first_visible = std::clamp(focus - visible_rows + 1, 0, std::max(0, row_count - visible_rows));
        for (int row_index = first_visible; row_index < std::min(row_count, first_visible + visible_rows); ++row_index) {
            const ChoiceRow& row = rows[static_cast<size_t>(row_index)];
            // One line each, so all the character formats fit on a 25-line screen.
            const int control_row = top + 2 + row_index - first_visible;
            areas[row_index] = {control_row, left+2, 1, width-4};
            draw_label(control_row, left+2, labels[row_index]+":", attribute(DIALOG));
            fill(control_row, left+28, 1, width-31, row_index == focus ? BUTTON_SEL : FIELD);
            attrset(attribute(row_index == focus ? BUTTON_SEL : FIELD));
            text(control_row, left+29, row.options[static_cast<size_t>(row.chosen)], width-33);
            if (row.drops_list) text(control_row, left+width-4, "▼");
        }
        if (focus < row_count)
            hint_line(rows[static_cast<size_t>(focus)].drops_list ?
                "Up/Down  Field    Space  List    Left/Right  Change    Enter  OK    Esc  Cancel" :
                "Up/Down  Field    Left/Right  Change    Enter  OK    Esc  Cancel");
        buttons_row(top + height - 3, left, width, {"OK", "Cancel"}, focus - ok_focus);
        curs_set(0);
        refresh();

        read_input:
        wint_t key = 0;
        int status = 0;
        auto input = read_dialog_key(status, key);
        const auto buttons = button_areas(top + height - 3, left, width, {"OK", "Cancel"});
        std::copy(buttons.begin(), buttons.end(), areas.begin()+ok_focus);
        if (control_mouse(status, key, capture, areas, ok_focus, focus)) goto read_input;
        if (status == OK && key == L'\n') input.key = DialogKey::Enter;
        const auto action = dialog_action(input, false, focus >= ok_focus);
        if (status == ERR) continue;
        if (action == DialogAction::Cancel) return false;
        if (action == DialogAction::Accept) return focus != cancel_focus;
        if (action == DialogAction::Shortcut) {
            bool toggle = false;
            for (int row_index = 0; row_index < row_count; ++row_index) {
                if (hot_letter(labels[row_index]) != static_cast<wchar_t>(shortcut_lower(key))) continue;
                focus = row_index;
                // Only on/off rows toggle; two named choices still just take focus.
                toggle = rows[row_index].options == std::vector<std::string>{"Off", "On"};
                break;
            }
            if (!toggle) continue;
            status = OK;
            key = L' ';
        }
        const bool forward = (action == DialogAction::Next) || (status == KEY_CODE_YES && key == KEY_DOWN);
        const bool backward = action == DialogAction::Previous || (status == KEY_CODE_YES && key == KEY_UP);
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
            if (row.drops_list && next_option && status == OK) {
                auto listed = row.listed;
                if (listed.empty()) for (int option = 0; option < option_count; ++option) listed.push_back(option);
                std::vector<std::string> entries;
                for (int option : listed) entries.push_back(row.options[static_cast<size_t>(option)]);
                // Left and Right may have stepped to an option between the listed ones.
                const auto nearest = std::lower_bound(listed.begin(), listed.end(), row.chosen);
                const int start = static_cast<int>(std::min<std::ptrdiff_t>(nearest - listed.begin(), option_count - 1));
                const MouseRect field{areas[static_cast<size_t>(focus)].top, left+28, 1, width-31};
                const auto choice = drop_list(field, entries, start, row.typed_option ?
                    TypedCheck([&](const std::string& typed) { return row.typed_option(typed).has_value(); }) : TypedCheck());
                if (!choice) continue;
                row.chosen = choice->entry >= 0 ? listed[static_cast<size_t>(choice->entry)] : *row.typed_option(choice->typed);
                row.changed = true;
                continue;
            }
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

// Preferences lays out its check boxes before Colors and the action buttons.
bool preferences_dialog(const Redraw& redraw, ViewSettings& draft, Palette& palette, const Redraw& save_colors,
                        const Redraw& preview_screen) {
    // Each row has a unique shortcut so a letter toggles exactly one check box.
    // Row offsets reserve a heading above each group and a gap before the buttons.
    // One labelled preference, its draft member, and its row inside the dialog.
    struct CheckBox {
        const char* label;
        bool ViewSettings::*member;
        int row;
    };
    const std::vector<CheckBox> checks = {
        {"Show &All", nullptr, 2},
        {"&Tabs", &ViewSettings::tabs, 3},
        {"&Paragraph Marks", &ViewSettings::paragraph_marks, 4},
        {"&Spaces", &ViewSettings::spaces, 5},
        {"&Menu", &ViewSettings::menu, 7},
        {"&Window Borders", &ViewSettings::window_borders, 8},
        {"Message &Bar", &ViewSettings::message_bar, 9},
        {"&Horizontal", &ViewSettings::horizontal_scroll, 11},
        {"&Vertical", &ViewSettings::vertical_scroll, 12},
        {"Show &Line Numbers", &ViewSettings::line_numbers, 13},
        {"Show splash scr&een", &ViewSettings::splash_screen, 14},
        {"Mo&use", &ViewSettings::mouse, 15},
    };
    const int colors_focus = static_cast<int>(checks.size());
    const int preview_focus = preview_screen ? colors_focus + 1 : -1;
    const std::vector<std::string> more = {"C&olors...", preview_screen ? "P&review Screen..." : "Customize..."};
    const int ok_focus = colors_focus + (preview_screen ? 2 : 1);
    const int cancel_focus = ok_focus + 1;
    const int focus_count = cancel_focus + 1;
    int focus = 0;
    MouseButton capture;
    while (true) {
        redraw();
        constexpr int kDialogHeight = 21; // Groups, disabled buttons, hint and action buttons.
        const int width = std::min(COLS - 2, 48);
        const int top = std::max(0, (LINES - kDialogHeight) / 2);
        const int left = std::max(0, (COLS - width) / 2);
        box(top, left, kDialogHeight, width, DIALOG, "Preferences");
        attrset(attribute(DIALOG) | A_BOLD);
        text(top + 1, left + 2, "Non-printing characters", width - 4);
        text(top + 6, left + 2, "Show", width - 4);
        text(top + 10, left + 2, "Scroll Bars", width - 4);
        std::vector<MouseRect> areas(static_cast<size_t>(focus_count));
        for (int check_index = 0; check_index < colors_focus; ++check_index) {
            const auto& check = checks[static_cast<size_t>(check_index)];
            areas[check_index] = {top + check.row, left+3, 1, width-6};
            const int base = attribute(focus == check_index ? BUTTON_SEL : DIALOG);
            attrset(base);
            text(top + check.row, left + 3, (check.member ? draft.*(check.member) : show_all(draft))
                 ? "[X] " : "[ ] ");
            draw_label(top + check.row, left + 7, check.label, base);
        }
        buttons_row(top + 16, left, width, more,
                    focus == colors_focus ? 0 : focus == preview_focus ? 1 : -1, preview_screen ? -1 : 1, -1);
        attrset(attribute(DIALOG));
        // The bottom hint line leaves both button shadows unobstructed.
        buttons_row(top + 18, left, width, {"OK", "Cancel"}, focus - ok_focus);
        curs_set(0);
        refresh();
        read_input:
        wint_t key = 0;
        int status = 0;
        auto input = read_dialog_key(status, key);
        areas[colors_focus] = button_areas(top+16, left, width, more)[0];
        if (preview_screen) areas[preview_focus] = button_areas(top+16, left, width, more)[1];
        const auto buttons = button_areas(top+18, left, width, {"OK", "Cancel"});
        std::copy(buttons.begin(), buttons.end(), areas.begin()+ok_focus);
        if (control_mouse(status, key, capture, areas, colors_focus, focus)) goto read_input;
        if (status == OK && key == L'\n') input.key = DialogKey::Enter;
        const auto action = dialog_action(input, false, focus >= colors_focus);
        if (status == ERR) continue;
        if (action == DialogAction::Cancel) return false;
        if (action == DialogAction::Accept) {
            if (focus == colors_focus) { colors_dialog(redraw, palette, save_colors); continue; }
            if (focus == preview_focus) { preview_screen(); continue; }
            return focus != cancel_focus;
        }
        if (focus >= colors_focus && status == KEY_CODE_YES && (key == KEY_LEFT || key == KEY_RIGHT)) {
            focus = colors_focus + (focus - colors_focus + (key == KEY_LEFT ? focus_count - colors_focus - 1 : 1)) % (focus_count - colors_focus);
            continue;
        }
        // Checkbox rows also accept choice arrows, matching the other column forms.
        if (focus < colors_focus && status == KEY_CODE_YES && (key == KEY_LEFT || key == KEY_RIGHT)) {
            status = OK;
            key = L' ';
        }
        if (action == DialogAction::Next || (status == KEY_CODE_YES && key == KEY_DOWN)) {
            focus = (focus + 1) % focus_count;
        } else if (action == DialogAction::Previous || (status == KEY_CODE_YES && key == KEY_UP)) {
            focus = (focus + focus_count - 1) % focus_count;
        } else if (status == OK && key == L' ') {
            if (focus == ok_focus) return true;
            if (focus == cancel_focus) return false;
            if (focus == colors_focus) { colors_dialog(redraw, palette, save_colors); continue; }
            if (focus == preview_focus) { preview_screen(); continue; }
            const auto member = checks[static_cast<size_t>(focus)].member;
            if (member) draft.*member = !(draft.*member);
            else set_show_all(draft, !show_all(draft));
        } else if (status == OK) {
            const auto letter = static_cast<wchar_t>(shortcut_lower(key));
            if (letter == L'o') { colors_dialog(redraw, palette, save_colors); continue; }
            if (letter == L'r' && preview_screen) { preview_screen(); continue; }
            for (int check_index = 0; check_index < colors_focus; ++check_index) {
                const auto& check = checks[static_cast<size_t>(check_index)];
                if (hot_letter(check.label) != letter) continue;
                focus = check_index;
                if (check.member) draft.*(check.member) = !(draft.*(check.member));
                else set_show_all(draft, !show_all(draft));
                break;
            }
        }
    }
}

int ask(const Redraw& redraw, const std::string& title, const std::vector<std::string>& lines,
        const std::vector<std::string>& buttons, int focus) {
    MouseButton capture;
    int width = 0;
    for (const auto& line : lines) width = std::max(width, width_of(line));
    int buttons_width = 0;
    for (const auto& button : buttons) buttons_width += width_of(button) + 6;
    width = std::min(std::max({width + 6, buttons_width + 4, width_of(title) + 6}), COLS);
    int height = static_cast<int>(lines.size()) + 6;   // a blank line sets the buttons apart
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
        buttons_row(top + height - 3, left, width, buttons, focus);
        curs_set(0);
        refresh();
        read_input:
        wint_t key = 0;
        int status = 0;
        auto input = read_dialog_key(status, key);
        if (control_mouse(status, key, capture, button_areas(top+height-3, left, width, buttons), 0, focus)) goto read_input;
        if (status == OK && key == L'\n') input.key = DialogKey::Enter;
        const auto action = dialog_action(input, false, true);
        if (status == ERR) continue;
        const int button_count = static_cast<int>(buttons.size());
        if (action == DialogAction::Cancel) { curs_set(1); return -1; }
        if (action == DialogAction::Accept) { curs_set(1); return focus; }
        if (action == DialogAction::Next || (status == KEY_CODE_YES && key == KEY_RIGHT))
            focus = (focus + 1) % button_count;
        if (action == DialogAction::Previous || (status == KEY_CODE_YES && key == KEY_LEFT))
            focus = (focus + button_count - 1) % button_count;
        if (action == DialogAction::Shortcut) {
            for (int button_index = 0; button_index < button_count; ++button_index) {
                const auto& label = buttons[button_index];
                const wchar_t letter = label == "Yes" ? L'y' : label == "No" ? L'n' : hot_letter(label);
                if (letter && letter == static_cast<wchar_t>(shortcut_lower(key))) { curs_set(1); return button_index; }
            }
        }
    }
}

}  // namespace ep::ui
