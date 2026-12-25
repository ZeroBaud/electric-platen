#include "ui/form_dialog.hpp"
#include "ui/tui_parts.hpp"
#include "core/utf8.hpp"
#include <algorithm>

namespace ep::ui {
namespace {
// Per-dialog editing state keeps a selected field easy to replace by typing.
struct FormState {
    int focus = 0; // Fields, OK and Cancel in Tab order.
    size_t caret = 0; // Character position in measurement or UTF-8 text.
    bool replace = true; // First typed character replaces the existing field.
    std::string error; // Remains visible until the next edit or successful validation.
    MouseButton capture; // Match a press and release on the same control.
    // A focus move selects the complete value, as in a desktop word processor.
    void focus_on(int target) { focus = target; caret = 0; replace = true; error.clear(); }
};
// A field takes one row, and one more when a heading stands above it. If the rows
// don't fit, the form scrolls to keep the field in use visible.
struct FormGeometry {
    int width, height, top, left, visible, first; // Bounds, rows shown and the first of them.
    std::vector<int> rows; // Each field's row in the whole form, from 0.
    std::vector<MouseRect> areas; // Shared drawing and hit-test rectangles; empty when scrolled away.
};
// Compute fresh bounds after a terminal resize without holding stale mouse targets.
FormGeometry geometry(const FormState& state, const std::vector<FormField>& fields, const std::vector<std::string>& labels) {
    const int form_width = labels.size() > 2 ? 66 : 58; // More buttons need more room.
    constexpr int field_column = 30, field_width = 18;
    const int count = static_cast<int>(fields.size());
    FormGeometry place{};
    int rows = 0;
    for (const auto& field : fields) {
        rows += !field.heading.empty();
        place.rows.push_back(rows++);
    }
    place.width = std::min(COLS - 2, form_width);
    place.visible = std::max(1, std::min(rows, LINES - 10));
    place.height = place.visible + 8;
    place.top = std::max(0, (LINES - place.height) / 2);
    place.left = std::max(0, (COLS - place.width) / 2);
    place.first = state.focus < count ? std::max(0, place.rows[static_cast<size_t>(state.focus)] - place.visible + 1)
                                      : rows - place.visible;
    place.areas.resize(fields.size() + labels.size());
    for (size_t field = 0; field < fields.size(); ++field) {
        const int row = place.rows[field] - place.first;
        if (row < 0 || row >= place.visible) continue;
        place.areas[field] = fields[field].check ? MouseRect{place.top + 2 + row, place.left + 4, 1, place.width - 8}
                                                 : MouseRect{place.top + 2 + row, place.left + field_column, 1, field_width};
    }
    const auto buttons = button_areas(place.top + place.height - 3, place.left, place.width, labels);
    std::copy(buttons.begin(), buttons.end(), place.areas.begin() + static_cast<std::ptrdiff_t>(count));
    return place;
}
// A blank field makes no request, including when the user clears a mixed value.
bool validate(std::vector<FormField>& fields, FormState& state) {
    for (size_t field = 0; field < fields.size(); ++field) {
        auto& entry = fields[field];
        if (!entry.changed || entry.value.empty()) continue;
        if (entry.valid && !entry.valid(entry.value)) {
            state.focus_on(static_cast<int>(field));
            state.error = "Invalid " + entry.label + ". Check the units and range.";
            return false;
        }
    }
    return true;
}
// Draw from one field model so labels, keyboard focus and mouse bounds agree.
void draw_form(const Redraw& redraw, const std::string& title, const std::vector<FormField>& fields,
               const std::vector<std::string>& labels, const FormState& state, const FormGeometry& place,
               const std::string& note, const std::vector<std::string>& buttons) {
    redraw();
    box(place.top, place.left, place.height, place.width, DIALOG, title);
    for (size_t field = 0; field < fields.size(); ++field) {
        const auto& entry = fields[field];
        const auto& area = place.areas[field];
        const int heading = place.rows[field] - 1 - place.first;
        if (!entry.heading.empty() && heading >= 0 && heading < place.visible) {
            attrset(attribute(DIALOG) | A_BOLD);
            text(place.top + 2 + heading, place.left + 2, entry.heading, place.width - 4);
        }
        if (!area.height) continue;
        const bool focused = state.focus == static_cast<int>(field);
        if (entry.check) {
            const int look = attribute(focused ? BUTTON_SEL : DIALOG);
            attrset(look);
            text(area.top, area.left, entry.value == "On" ? "[X] " : entry.value == "Off" ? "[ ] " : "[-] ");
            draw_label(area.top, area.left + 4, labels[field], look);
            continue;
        }
        draw_label(area.top, place.left + 4, labels[field], attribute(DIALOG));
        const Pair surface = focused && state.replace ? BUTTON_SEL : FIELD;
        fill(area.top, area.left, 1, area.width, surface);
        attrset(attribute(surface));
        const size_t first = focused && !state.replace && state.caret>static_cast<size_t>(area.width-5) ?
            state.caret-static_cast<size_t>(area.width-5) : 0;
        text(area.top, area.left + 1, to_utf8(from_utf8(entry.value).substr(first)), area.width - 4);
        if (!entry.choices.empty()) text(area.top, area.left + area.width - 2, "\u25bc");
    }
    attrset(attribute(DIALOG));
    text(place.top + place.height - 5, place.left + 2,
         state.error.empty() ? note : state.error, place.width - 4);
    buttons_row(place.top + place.height - 3, place.left, place.width, buttons,
                state.focus - static_cast<int>(fields.size()), -1, static_cast<int>(buttons.size()) - 2);
    hint_line("Tab  Next    Down  List    Enter  OK    Esc  Cancel");
    const bool typing = state.focus < static_cast<int>(fields.size()) && fields[static_cast<size_t>(state.focus)].editable &&
        !fields[static_cast<size_t>(state.focus)].check;
    curs_set(typing && !state.replace ? 1 : 0);
    if (typing && !state.replace) {
        const auto& area = place.areas[static_cast<size_t>(state.focus)];
        move(area.top, area.left + 1 + static_cast<int>(std::min(state.caret, static_cast<size_t>(area.width - 5))));
    }
    refresh();
}
// A mixed check box turns on first.
void toggle(FormField& field) {
    field.value = field.value == "On" ? "Off" : "On";
    field.changed = true;
}
// Open the existing list widget; Escape leaves the original draft value untouched.
void choose(FormField& field, const MouseRect& area, FormState& state) {
    if (field.choices.empty()) return;
    const auto found = std::find(field.choices.begin(), field.choices.end(), field.value);
    const int current = found == field.choices.end() ? 0 : static_cast<int>(found - field.choices.begin());
    const auto choice = drop_list(area, field.choices, current, field.editable ? field.valid : TypedCheck{});
    if (!choice) return;
    field.value = choice->entry < 0 ? choice->typed : field.choices[static_cast<size_t>(choice->entry)];
    field.changed = true;
    state.replace = true;
    state.error.clear();
}
// Editing is confined to the small field; Ctrl+A, arrows and deletion follow usual text-box rules.
void edit(FormField& field, FormState& state, int status, wint_t key) {
    auto value=from_utf8(field.value);
    state.caret=std::min(state.caret,value.size());
    if (status==KEY_CODE_YES) {
        if (key==KEY_HOME) { state.caret=0; state.replace=false; }
        if (key==KEY_END) { state.caret=value.size(); state.replace=false; }
        if (key==KEY_LEFT) { if (state.caret) --state.caret; state.replace=false; }
        if (key==KEY_RIGHT) { if (state.replace) state.caret=value.size(); else if (state.caret<value.size()) ++state.caret; state.replace=false; }
    }
    if (status==OK && key==1) { state.replace=true; return; }
    const bool backspace=is_backspace(status,key), erase=status==KEY_CODE_YES && key==KEY_DC;
    const bool printable=status==OK && !backspace && key>=32 && key<=0x10FFFF; // Some terminals send Backspace as 127.
    if (!backspace && !erase && !printable) return;
    if (state.replace) { value.clear(); state.caret=0; state.replace=false; }
    else if (backspace && state.caret) value.erase(--state.caret,1);
    else if (erase && state.caret<value.size()) value.erase(state.caret,1);
    if (printable && value.size()<field.max_length) value.insert(state.caret++,1,static_cast<char32_t>(key));
    field.value=to_utf8(value); field.changed=true; state.error.clear();
}
} // namespace

// Keep form input local to the dialog until validation and an explicit OK.
bool form_dialog(const Redraw& redraw, const std::string& title, std::vector<FormField>& fields,
                 const std::string& note, const FormExtras& extras) {
    FormState state;
    const int count = static_cast<int>(fields.size());
    std::vector<std::string> plain = {"O", "C"}; // Reserve button shortcuts first.
    std::vector<std::string> buttons;
    for (const auto& button : extras.buttons) {
        plain.push_back(std::string(1, static_cast<char>(hot_letter(button.label))));
        buttons.push_back(button.label);
    }
    buttons.insert(buttons.end(), {"OK", "Cancel"});
    const int ok = count + static_cast<int>(extras.buttons.size()), cancel = ok + 1;
    for (const auto& field : fields) plain.push_back(field.label);
    auto labels = choice_labels(plain);
    labels.erase(labels.begin(), labels.begin() + 2 + static_cast<std::ptrdiff_t>(extras.buttons.size()));
    // Validation and the pending-edit hook run on every route to OK.
    const auto accept = [&] {
        if (!validate(fields, state)) return false;
        state.error = extras.accept ? extras.accept(fields) : "";
        return state.error.empty();
    };
    // Other fields can depend on the one that changed.
    const auto toggle_check = [&](int field) {
        toggle(fields[static_cast<size_t>(field)]);
        if (extras.changed) extras.changed(fields, static_cast<size_t>(field));
    };
    while (true) {
        const auto place = geometry(state, fields, buttons);
        draw_form(redraw, title, fields, labels, state, place, note, buttons);
        int status = 0;
        wint_t key = 0;
        auto input = read_dialog_key(status, key);
        const bool mouse = status == KEY_CODE_YES && key == KEY_MOUSE;
        const int old_focus = state.focus;
        std::optional<MouseEvent> pointer;
        if (control_mouse(status, key, state.capture, place.areas, count, state.focus, &pointer)) continue;
        if (mouse && state.focus != old_focus) state.focus_on(state.focus);
        if (mouse) input.key = state.focus >= count ? DialogKey::Enter : DialogKey::Control;
        const auto action = dialog_action(input, state.focus < count, state.focus >= count);
        if (action == DialogAction::Cancel) { curs_set(1); return false; }
        if (action == DialogAction::Next || action == DialogAction::Previous) {
            state.focus_on((state.focus + cancel + 1 + (action == DialogAction::Next ? 1 : -1)) % (cancel + 1));
            continue;
        }
        if (action == DialogAction::Shortcut) {
            const wchar_t letter = static_cast<wchar_t>(shortcut_lower(key));
            if (letter == L'o') { if (accept()) { curs_set(1); return true; } }
            else if (letter == L'c') { curs_set(1); return false; }
            else {
                for (const auto& button : extras.buttons)
                    if (hot_letter(button.label) == letter) state.error = button.run(fields);
                for (int field = 0; field < count; ++field)
                    if (hot_letter(labels[static_cast<size_t>(field)]) == letter) {
                        state.focus_on(field);
                        if (fields[static_cast<size_t>(field)].check) toggle_check(field);
                    }
            }
            continue;
        }
        if (action == DialogAction::Accept) {
            if (state.focus == cancel) { curs_set(1); return false; }
            if (state.focus >= count && state.focus < ok) state.error = extras.buttons[static_cast<size_t>(state.focus - count)].run(fields);
            else if (accept()) { curs_set(1); return true; }
            continue;
        }
        if (state.focus >= count || input.alt) continue;
        auto& field = fields[static_cast<size_t>(state.focus)];
        const auto previous_value = field.value;
        const auto& area = place.areas[static_cast<size_t>(state.focus)];
        if (field.check) {
            if (mouse || (status == OK && key == L' ')) toggle_check(state.focus);
            continue;
        }
        if (mouse && field.editable && pointer && pointer->column < area.left + area.width - 3) {
            if (old_focus == state.focus) {
                state.replace = false;
                const size_t first=state.caret>static_cast<size_t>(area.width-5) ? state.caret-static_cast<size_t>(area.width-5) : 0;
                state.caret=std::min(from_utf8(field.value).size(),first+static_cast<size_t>(std::max(0,pointer->column-area.left-1)));
            }
            continue;
        }
        if (mouse || (status == KEY_CODE_YES && key == KEY_DOWN) || (status == OK && key == L' ' && (!field.editable || state.replace)))
            choose(field, place.areas[static_cast<size_t>(state.focus)], state);
        else if (field.editable) edit(field, state, status, key);
        else if (status == OK && shortcut_alpha(key)) {
            const auto found = std::find(field.choices.begin(), field.choices.end(), field.value);
            const int current = found == field.choices.end() ? -1 : static_cast<int>(found - field.choices.begin());
            const int chosen = next_initial(field.choices, current, static_cast<char>(key));
            if (chosen >= 0) { field.value = field.choices[static_cast<size_t>(chosen)]; field.changed = true; }
        }
        if (extras.changed && field.value != previous_value) extras.changed(fields, static_cast<size_t>(state.focus));
    }
}
} // namespace ep::ui
