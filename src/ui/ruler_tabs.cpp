// Setting tab stops on the ruler itself, with the mouse or the keys.
#include <algorithm>
#include <cstdlib>
#include <stdexcept>
#include <string>

#include "core/ruler.hpp"
#include "ui/screen_parts.hpp"
#include "ui/tui_parts.hpp"

namespace ep {

// The ruler cell under a screen column, counted from the left margin of the text.
int Screen::ruler_cell(int column) const {
    return column - geometry().text_left - drawn_ruler_left_ + static_cast<int>(first_column_);
}

// Shows what the ruler would be, without changing the document yet.
void Screen::preview_ruler(const std::vector<TabEdit>& edits) {
    ruler_preview_.reset();
    try {
        if (!edits.empty()) ruler_preview_ = tabs_change(editor_.document().shown_para_format(editor_.cursor().paragraph), edits);
    } catch (const std::invalid_argument&) {} // Too many stops: said when it is let go.
}

// Applies the edits to every paragraph of the selection, as one Undo step.
void Screen::apply_ruler(const std::vector<TabEdit>& edits, const std::string& done) {
    ruler_preview_.reset();
    try {
        editor_.format_tabs(edits);
        message_ = done;
    } catch (const std::invalid_argument& error) { message_ = std::string(" ") + error.what(); }
}

// Takes a mouse event that belongs to the ruler. False when it is for something else.
bool Screen::ruler_mouse(const ui::MouseEvent& event) {
    const auto view = geometry();
    if (event.button != 1 || view.ruler_row < 0) return false;
    const auto& format = editor_.document().shown_para_format(editor_.cursor().paragraph);
    const int columns = editor_.layout().columns_for(editor_.cursor().paragraph);
    if (event.kind == ui::MouseKind::Press) {
        const int cell = ruler_cell(event.column);
        ruler_grab_.reset();
        if (event.row != view.ruler_row || cell < 0 || cell >= columns) return event.row == view.ruler_row;
        message_.clear();
        if (event.double_click) {
            // The first click of the two may just have set a stop here; the box shows it.
            command(TABS);
            return true;
        }
        if (cell > 0) ruler_grab_ = cell;
        return true;
    }
    if (!ruler_grab_) return false;
    // A row above or below still counts as the ruler, as a hand is not that steady.
    const bool off_ruler = std::abs(event.row - view.ruler_row) > 1;
    const int cell = std::clamp(ruler_cell(event.column), 1, std::max(1, columns - 1));
    const auto edit = ruler_drag(format, *ruler_grab_, cell, off_ruler);
    const std::vector<TabEdit> edits = edit ? std::vector<TabEdit>{*edit} : std::vector<TabEdit>{};
    if (event.kind == ui::MouseKind::Move) { preview_ruler(edits); return true; }
    if (event.kind == ui::MouseKind::Release) {
        ruler_grab_.reset();
        ruler_preview_.reset();
        if (edit) apply_ruler(edits, edit->action == TabEdit::Clear ? " Tab stop removed" :
            (edit->previous_position ? " Tab stop moved to " : " Tab stop set at ") + measurement_label(edit->position));
        return true;
    }
    return true;
}

// Format > Tabs on Ruler: a marker on the ruler that the arrow keys move.
void Screen::ruler_keys() {
    const bool shown = settings_.view.ruler;
    settings_.view.ruler = true; // Shown while it is in use, whatever View says.
    std::vector<TabEdit> edits;
    const auto original = editor_.document().shown_para_format(editor_.cursor().paragraph);
    int marker = 0;
    std::string problem;
    bool accepted = false;
    while (true) {
        const auto view = geometry();
        const int columns = editor_.layout().columns_for(editor_.cursor().paragraph);
        preview_ruler(edits);
        const FormatBytes& format = ruler_preview_ ? *ruler_preview_ : original;
        help_override_ = !problem.empty() ? problem :
            " \u2190\u2192 Tab  Move    L C R D  Set stop    Del  Remove    Enter  OK    Esc  Cancel";
        draw();
        // The marker can go as far as the ruler shows.
        const int first = std::max(1, ruler_cell(view.text_left));
        const int last = std::max(first, std::min(columns - 1, ruler_cell(view.text_left + view.text_width - 1)));
        marker = std::clamp(marker, first, last);
        const int column = view.text_left + drawn_ruler_left_ - static_cast<int>(first_column_) + marker;
        mvchgat(view.ruler_row, column, 1, A_REVERSE | A_BOLD, static_cast<short>(PAIR_NUMBER(ui::attribute(ui::BUTTON_SEL))), nullptr);
        curs_set(1);
        move(view.ruler_row, column);
        refresh();
        drawn_ruler_ = {-1, 0}; // Drawn again without the marker next time.
        int status = 0;
        wint_t key = 0;
        const auto input = ui::read_dialog_key(status, key);
        problem.clear();
        if (status == ERR || input.alt) continue;
        if (input.key == ui::DialogKey::Escape) break;
        if (input.key == ui::DialogKey::Enter) { accepted = true; break; }
        if (input.key == ui::DialogKey::Next || input.key == ui::DialogKey::Previous) {
            const auto stop = next_stop_cell(format, marker, input.key == ui::DialogKey::Next ? 1 : -1);
            if (stop) marker = *stop;
            continue;
        }
        if (status == KEY_CODE_YES && key == KEY_MOUSE) {
            const auto event = ui::read_mouse();
            if (event && event->kind == ui::MouseKind::Press && event->button == 1 && event->row == view.ruler_row)
                marker = ruler_cell(event->column);
            continue;
        }
        if (status == KEY_CODE_YES && key == KEY_LEFT) --marker;
        else if (status == KEY_CODE_YES && key == KEY_RIGHT) ++marker;
        else if (status == KEY_CODE_YES && key == KEY_HOME) marker = first;
        else if (status == KEY_CODE_YES && key == KEY_END) marker = last;
        else {
            const auto here = stop_at_cell(format, marker);
            TabEdit edit;
            if ((status == KEY_CODE_YES && (key == KEY_DC || key == KEY_BACKSPACE)) || (status == OK && (key == 127 || key == 8))) {
                if (!here) continue;
                edit = {TabEdit::Clear, here->position, {}, {}, {}};
            } else if (status == OK) {
                // Small and capital letters, in the order of Word's codes.
                const size_t letter = std::wstring(L"lLcCrRdD").find(static_cast<wchar_t>(key));
                if (letter == std::wstring::npos) continue;
                const size_t kind = letter / 2;
                edit = {TabEdit::Set, here ? here->position : marker * kRulerCellTwips, {}, static_cast<unsigned>(kind), {}};
            } else continue;
            try {
                tabs_change(format, {edit});
                edits.push_back(edit);
            } catch (const std::invalid_argument& error) { problem = std::string(" ") + error.what(); }
        }
    }
    help_override_.clear();
    ruler_preview_.reset();
    settings_.view.ruler = shown;
    if (accepted && !edits.empty()) apply_ruler(edits, " Tab stops changed");
}

} // namespace ep
