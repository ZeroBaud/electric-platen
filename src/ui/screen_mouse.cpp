// Pointer actions use editor commands and the existing viewport, never document copies.
#include "ui/screen_parts.hpp"
#include "ui/mouse_furniture.hpp"
#include "ui/mouse_position.hpp"
#include <algorithm>

namespace ep {
void Screen::mouse_scroll(int rows, int columns) {
    const auto view = geometry();
    const auto& layout = editor_.layout();
    size_t total = layout.last_known_rows();
    if (settings_.view.layout) total = ui::layout_scroll_rows(editor_,first_row_);
    const auto shifted = [](size_t first, int delta, size_t maximum) {
        return static_cast<size_t>(std::clamp<int64_t>(static_cast<int64_t>(first) + delta, 0,
            static_cast<int64_t>(maximum)));
    };
    first_row_ = shifted(first_row_, rows, total > static_cast<size_t>(view.text_height) ? total - view.text_height : 0);
    first_column_ = shifted(first_column_, columns,
        static_cast<size_t>(std::max(0, layout.widest_columns()+(settings_.view.layout?4:0) - view.text_width)));
    mouse_viewport_ = true;
}
void Screen::handle_mouse(const ui::MouseEvent& event) {
    if (!settings_.view.mouse) return;
    if (event.kind == ui::MouseKind::Release && edge_drag_) { edge_drag_.reset(); timeout(-1); }
    if (event.kind == ui::MouseKind::Press && edge_drag_) { edge_drag_.reset(); timeout(-1); }
    const auto view = geometry();
    const auto position = [&](int row, int column) {
        return ui::position_under_cell(editor_, view, settings_.view.layout, first_row_, first_column_, row, column);
    };
    const auto viewport = ui::view_geometry(settings_.view,LINES,COLS);
    const ui::MouseRect text_area{viewport.text_top,viewport.text_left,viewport.text_height,viewport.text_width};
    if (event.kind == ui::MouseKind::WheelUp || event.kind == ui::MouseKind::WheelDown) {
        if (text_area.contains(event.row, event.column)) mouse_scroll(event.kind == ui::MouseKind::WheelUp ? -3 : 3);
        return;
    }
    if (ruler_mouse(event)) return;
    int hit = -1;
    if (settings_.view.window_borders && ui::close_area(view.window_top, COLS).contains(event.row, event.column)) hit = 0;
    if (event.kind == ui::MouseKind::Press && event.button == 1 &&
        ui::status_style_area(view.status_row, COLS).contains(event.row, event.column)) {
        with_styles("Apply Style", [this] { style_dropdown(); });
        return;
    }
    constexpr int first_alignment = 4; // Hits 1 to 3 are bold, italic and underline.
    if (view.ribbon_row >= 0) {
        const auto fields = ui::ribbon_fields(view.ribbon_row, ribbon_font_width());
        for (int field = 0; field < 2; ++field)
            // Like a menu, a list opens on the press, so dragging into it can choose.
            if (event.kind == ui::MouseKind::Press && event.button == 1 &&
                fields[field].contains(event.row, event.column)) {
                command(field == 0 ? FONT : FONT_SIZE);
                return;
            }
        const auto buttons = ui::ribbon_buttons(view.ribbon_row, COLS);
        for (int button = 0; button < 3; ++button)
            if (buttons[button].contains(event.row, event.column)) hit = button + 1;
        const auto alignments = ui::alignment_buttons(view.ribbon_row, COLS);
        for (int button = 0; button < 4 && ui::alignment_fits(ribbon_font_width(), COLS); ++button)
            if (alignments[button].contains(event.row, event.column)) hit = first_alignment + button;
    }
    const int activated = mouse_button_.update(event, hit);
    if (activated == 0) { command(NEW); return; }
    if (activated >= first_alignment) {
        ParagraphPatch patch;
        patch[static_cast<size_t>(ParagraphField::Alignment)] = activated - first_alignment;
        try {
            editor_.format_paragraph(patch);
            const char* names[] = {"Left aligned", "Centered", "Right aligned", "Justified"};
            message(names[activated - first_alignment]);
        } catch (const std::exception& error) { message(error.what()); }
        return;
    }
    if (activated > 0) {
        const CharacterField fields[] = {CharacterField::Bold, CharacterField::Italic, CharacterField::Underline};
        editor_.toggle_character(fields[activated-1]);
        return;
    }
    if (event.kind == ui::MouseKind::Press && event.button == 1 && (settings_.view.menu || menu_active_)) {
        const int menu = menu_bar_.menu_at(event.row, event.column);
        if (menu >= 0) { open_menu(menu, true); return; }
    }
    int total = static_cast<int>(editor_.layout().last_known_rows());
    if (settings_.view.layout) total = static_cast<int>(ui::layout_scroll_rows(editor_,first_row_));
    const auto vertical = ui::vertical_bar_area(view.text_top,view.text_height,COLS);
    const auto horizontal = ui::horizontal_bar_area(view.window_bottom,COLS);
    if (settings_.view.vertical_scroll) {
        const int first = vertical_mouse_.update(event, vertical, true, total, view.text_height, static_cast<int>(first_row_));
        if (first != static_cast<int>(first_row_)) mouse_scroll(first - static_cast<int>(first_row_));
    }
    const int page_width = editor_.layout().widest_columns()+(settings_.view.layout?4:0);
    if (settings_.view.horizontal_scroll && page_width > view.text_width) {
        const int first = horizontal_mouse_.update(event, horizontal, false,
            page_width, view.text_width, static_cast<int>(first_column_));
        if (first != static_cast<int>(first_column_)) mouse_scroll(0, first - static_cast<int>(first_column_));
    }
    if (event.button != 1) return;
    if (event.kind == ui::MouseKind::Press) {
        mouse_selecting_ = text_area.contains(event.row, event.column);
        if (!mouse_selecting_) return;
        if (event.double_click) {
            const Position place = position(event.row, event.column);
            const auto& text = editor_.document()[place.paragraph];
            editor_.place_cursor(place);
            // A footnote's number leads to its text, and the number there leads back.
            const bool number = place.offset < text.size() && is_note_number(text[place.offset]);
            if (!number || !editor_.other_end_of_note()) editor_.select_word(place);
            mouse_selecting_ = false;
        }
        else editor_.place_cursor(position(event.row, event.column), event.shift);
    } else if (mouse_selecting_ && (event.kind == ui::MouseKind::Move || event.kind == ui::MouseKind::Release)) {
        if (event.kind == ui::MouseKind::Move) {
            const size_t previous_row = first_row_, previous_column = first_column_;
            if (event.row <= view.text_top) mouse_scroll(-1);
            if (event.row >= view.text_top+view.text_height-1) mouse_scroll(1);
            if (event.column <= view.text_left) mouse_scroll(0,-1);
            if (event.column >= view.text_left+view.text_width-1) mouse_scroll(0,1);
            if (first_row_ != previous_row || first_column_ != previous_column) { edge_drag_ = event; timeout(60); }
            else if (edge_drag_) { edge_drag_.reset(); timeout(-1); }
        }
        editor_.place_cursor(position(std::clamp(event.row, view.text_top, view.text_top+view.text_height-1),
            std::clamp(event.column, view.text_left, view.text_left+view.text_width-1)), true);
        if (event.kind == ui::MouseKind::Release) mouse_selecting_ = false;
    }
}
}
