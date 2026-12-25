// Reuse Draft's row painter when mouse scrolling leaves its caret off screen.
#include "ui/screen_parts.hpp"
namespace ep {
void Screen::draw_mouse_draft() {
    const auto view = geometry();
    const auto& settings = settings_.view;
    const bool everything = !screen_valid_ || drawn_lines_ != LINES || drawn_columns_ != COLS ||
        drawn_first_column_ != first_column_ || drawn_page_width_ != editor_.layout().widest_columns() ||
        drawn_settings_ != settings;
    if (everything) {
        ui::fill(0, 0, LINES, COLS, ui::TEXT);
        drawn_rows_.assign(static_cast<size_t>(view.text_height), RowPicture());
        drawn_lines_ = LINES;
        drawn_columns_ = COLS;
        drawn_first_column_ = first_column_;
        drawn_page_width_ = editor_.layout().widest_columns();
        drawn_settings_ = settings;
        std::fill(std::begin(drawn_thumbs_), std::end(drawn_thumbs_), -1);
        if (settings.menu || menu_active_) menu_bar_.draw();
        if (settings.window_borders)
            for (int row = view.window_top+1; row <= view.window_bottom; ++row) {
                attrset(ui::attribute(ui::TEXT));
                ui::text(row, 0, ui::symbol(ui::Symbol::LeftEdge));
            }
    }
    if (settings.ribbon) draw_ribbon(view, everything);
    if (settings.window_borders) draw_title(view, everything);
    if (settings.ruler) draw_ruler(view, everything);
    draw_page(view, everything);
    draw_scroll_bars(view);
    if (settings.status_bar) draw_status_bar(view, everything);
    const std::string help = !help_override_.empty() ? help_override_ : !message_.empty() ? message_ :
        settings.message_bar ? " Esc  Menus    F1  About    Ctrl+S  Save    Ctrl+F  Search" : "";
    if (everything || help != drawn_help_) {
        ui::fill(view.message_row, 0, 1, COLS, ui::MESSAGE);
        attrset(ui::attribute(ui::MESSAGE));
        ui::text(view.message_row, 0, help, COLS);
        drawn_help_ = help;
    }
}
}
