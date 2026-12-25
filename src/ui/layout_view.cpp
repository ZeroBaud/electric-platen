// Editable sheets: page placement is separate from the shared Draft line renderer.
#include "ui/screen_parts.hpp"
#include "core/utf8.hpp"
#include "ui/mouse_position.hpp"
#include "ui/mouse_furniture.hpp"
#include <algorithm>

namespace ep {

// Keep curses types out of Screen's public header and retain one reusable row surface.
struct LayoutCanvas {
    std::vector<std::pair<int, WINDOW*>> rows; // One clipped scratch row per visible column width.
    int width = 0; // Resize the surface only when the terminal width changes.
};

// Release the scratch row with the screen that owns it.
Screen::~Screen() {
    if (layout_canvas_) {
        for (const auto& surface : layout_canvas_->rows) delwin(surface.second);
        delete layout_canvas_;
    }
}

// Draft owns all line decorations; draw into a scratch row and copy only this column.
void Screen::draw_layout_line(const LayoutPicture& tile) {
    if (!layout_canvas_) layout_canvas_ = new LayoutCanvas;
    auto& canvas = *layout_canvas_;
    if (canvas.width != COLS) {
        for (const auto& surface : canvas.rows) delwin(surface.second);
        canvas.rows.clear();
        canvas.width = COLS;
    }
    auto found = std::find_if(canvas.rows.begin(), canvas.rows.end(),
        [&](const auto& surface) { return surface.first == tile.width; });
    if (found == canvas.rows.end()) {
        WINDOW* row = newpad(1, tile.width);
        if (!row) return;
        canvas.rows.push_back({tile.width, row});
        found = canvas.rows.end() - 1;
    }
    WINDOW* const surface = found->second;
    const auto view = geometry();
    const int raw_left = view.text_left + tile.place.left - 1 - static_cast<int>(first_column_);
    const int skipped = tile.left - raw_left;
    const size_t saved_column = first_column_;
    const bool borders = settings_.view.window_borders;
    column_geometry_ = view;
    column_geometry_->text_top = 0;
    column_geometry_->text_left = 1;
    column_geometry_->text_width = std::max(1, tile.width - 1);
    first_column_ = static_cast<size_t>(skipped);
    settings_.view.window_borders = false;
    WINDOW* const screen = stdscr;
    stdscr = surface;
    draw_row(0, tile.picture, tile.place.line);
    // The row renderer uses Draft's pagination; fields need the printed page identity.
    if (editor_.layout().has_fields(tile.picture.line.paragraph)) {
        Line printed = tile.picture.line;
        printed.page_number = tile.place.page;
        draw_text_line(0, printed, tile.picture);
    }
    stdscr = screen;
    first_column_ = saved_column;
    settings_.view.window_borders = borders;
    column_geometry_.reset();
    copywin(surface, screen, 0, 0, tile.row, tile.left, tile.row, tile.left + tile.width - 1, FALSE);
}

// Paint only changed visible column rows; cursor motion normally changes no cells.
void Screen::draw_layout() {
    const auto view = geometry();
    const auto& layout = editor_.layout();
    const auto& document = editor_.document();
    auto& pages = editor_.page_view();
    const auto cursor = pages.locate(editor_.cursor(), document, layout);
    const size_t previous_row = drawn_layout_first_row_, previous_column = drawn_layout_first_column_;
    if (!mouse_viewport_) {
    // Bring the bar and space above the text into view too; the cursor itself comes first.
    first_row_ = std::min(first_row_, layout.positioned_paragraphs().empty() ?
        pages.top_row(editor_.line(), document, layout) : cursor.row);
    if (cursor.row >= first_row_ + static_cast<size_t>(view.text_height))
        first_row_ = cursor.row - static_cast<size_t>(view.text_height) + 1;
    const size_t cursor_column = static_cast<size_t>(cursor.left) + editor_.column() - 1;
    if (cursor_column < first_column_) first_column_ = cursor_column;
    if (cursor_column >= first_column_ + static_cast<size_t>(view.text_width))
        first_column_ = cursor_column - static_cast<size_t>(view.text_width) + 1;
    }
    const bool same_window = screen_valid_ && drawn_lines_ == LINES && drawn_columns_ == COLS &&
        drawn_settings_ == settings_.view && previous_column == first_column_ && drawn_layout_left_ == view.text_left;
    // Window rows, first to end, that hold nothing yet: those that scrolling a few lines uncovered.
    const auto uncovered = same_window ? scroll_layout(view, previous_row) : std::pair<int, int>{0, 0};
    const bool scrolled = uncovered.first < uncovered.second;
    const bool everything = !same_window || (previous_row != first_row_ && !scrolled);
    if (everything) {
        ui::fill(0, 0, LINES, COLS, ui::TEXT);
        drawn_lines_ = LINES;
        drawn_columns_ = COLS;
        drawn_settings_ = settings_.view;
        layout_pictures_.clear();
        // The row under the text shows the scroll bar only when there is something to scroll.
        if (const auto desk = ui::desk_attribute(); desk && view.window_bottom >= view.text_top + view.text_height)
            ui::fill(view.window_bottom, 0, 1, COLS, *desk);
        if (settings_.view.menu || menu_active_) menu_bar_.draw();
    }
    if (!everything && !scrolled && drawn_layout_revision_ == layout.revision() &&
        !drawn_layout_selected_ && !editor_.has_selection()) {
        draw_layout_bars(view, false);
        return;
    }
    const size_t last_row = first_row_ + static_cast<size_t>(view.text_height);
    std::vector<LayoutPicture> wanted;
    std::vector<size_t> earlier; // For each wanted line, its place among those already drawn, if any.
    // Both lists are in reading order, so one walk through the drawn lines finds every match.
    size_t next_drawn = 0;
    constexpr size_t not_drawn = static_cast<size_t>(-1);
    bool reflowed = false;
    size_t sheet_row = first_row_;
    while (sheet_row < last_row) {
        const auto& page = pages.at_row(sheet_row, document, layout);
        // The body list also maps suppressed source rows for cursor navigation.
        std::vector<PageLine> visible;
        for (const auto& place : page.lines)
            if (!layout.line(place.line).running || layout.line(place.line).break_rule) visible.push_back(place);
        visible.insert(visible.end(), page.running.begin(), page.running.end());
        for (const auto& place : visible) {
            if (place.row < first_row_ || place.row >= last_row) continue;
            const int left = view.text_left + place.left - 1 - static_cast<int>(first_column_);
            const int clipped_left = std::max(left, view.window_left);
            // Lines broken as printed can run into the margin, where no other column stands.
            const int longer = layout.section_for(layout.line(place.line).paragraph).count == 1 ? layout.overflow() : 0;
            const int clipped_right = std::min(left + place.width + 2 + longer, view.window_left + view.window_width);
            if (clipped_left >= clipped_right) continue;
            const int row = view.text_top + static_cast<int>(place.row - first_row_);
            const bool drawn = next_drawn < layout_pictures_.size() && layout_pictures_[next_drawn].row == row &&
                layout_pictures_[next_drawn].left == clipped_left && layout_pictures_[next_drawn].width == clipped_right - clipped_left;
            // A line that is new anywhere else means the columns have flowed differently.
            if (!drawn && !(row >= uncovered.first && row < uncovered.second)) reflowed = true;
            earlier.push_back(drawn ? next_drawn : not_drawn);
            RowPicture seed;
            const RowPicture* old = drawn ? &layout_pictures_[next_drawn++].picture : &seed;
            if ((everything || !drawn) && !editor_.has_selection()) {
                // A forced redraw needs no checksum; compute it when this paragraph changes.
                const auto& line = layout.line(place.line);
                seed.kind = RowPicture::Text;
                seed.stamp = document.stamp(line.paragraph);
                seed.line.start = line.start;
                seed.line.length = line.length;
                old = &seed;
            }
            RowPicture picture = picture_of(layout.row_of(place.line), place.line, *old, place.fragment);
            if (place.fragment || positioned_paragraph(document.shown_para_format(picture.line.paragraph))) picture.section_width = place.width;
            if (layout.has_fields(picture.line.paragraph)) picture.page_number = place.page;
            wanted.push_back({place, std::move(picture), row, clipped_left, clipped_right - clipped_left});
        }
        const size_t following = page.top + static_cast<size_t>(page.height + 4);
        if (following <= sheet_row || (pages.settled(layout) && page.next >= layout.line_count())) break;
        sheet_row = following;
    }
    // Reflow can expose blank cells where an old column or section used to be.
    // So can a page that keeps its place but gets another number, as when numbers are switched off.
    std::vector<PageNumberMark> numbers;
    for (size_t row = first_row_; row < last_row;) {
        const auto& page = pages.at_row(row, document, layout);
        numbers.push_back(page_number_mark(page, layout.widest_columns()));
        const size_t following = page.top + static_cast<size_t>(page.height + 4);
        if (following <= row || (pages.settled(layout) && page.next >= layout.line_count())) break;
        row = following;
    }
    const bool renumbered = std::any_of(numbers.begin(), numbers.end(), [&](const PageNumberMark& mark) {
        return std::any_of(drawn_page_numbers_.begin(), drawn_page_numbers_.end(), [&](const PageNumberMark& drawn) {
            return drawn.row == mark.row && !(drawn == mark); });
    }) || (!scrolled && numbers != drawn_page_numbers_);
    drawn_page_numbers_ = std::move(numbers);
    const bool moved_rows = reflowed || renumbered || next_drawn != layout_pictures_.size();
    if (everything || moved_rows) draw_layout_background(view, view.text_top, view.text_top + view.text_height);
    else if (scrolled) draw_layout_background(view, uncovered.first, uncovered.second);
    for (size_t slot = 0; slot < wanted.size(); ++slot)
        if (everything || moved_rows || earlier[slot] == not_drawn ||
            !wanted[slot].picture.same_as(layout_pictures_[earlier[slot]].picture))
            draw_layout_line(wanted[slot]);
    layout_pictures_ = std::move(wanted);
    drawn_layout_first_row_ = first_row_;
    drawn_layout_first_column_ = first_column_;
    drawn_layout_left_ = view.text_left;
    drawn_layout_revision_ = layout.revision();
    drawn_layout_selected_ = editor_.has_selection();
    draw_layout_bars(view, everything);
}

// After moving a few lines, shift what is already drawn along with the text. Returns the screen
// rows this left empty, from the first to one past the last; none when it is not worth doing.
std::pair<int, int> Screen::scroll_layout(const ui::ViewGeometry& view, size_t previous_row) {
    constexpr size_t farthest = 3; // one key or wheel step; paging draws nearly everything anyway
    const bool forward = first_row_ > previous_row;
    const size_t distance = forward ? first_row_ - previous_row : previous_row - first_row_;
    if (!distance || distance > farthest || static_cast<size_t>(view.text_height) < farthest * 2) return {0, 0};
    const int shift = forward ? static_cast<int>(distance) : -static_cast<int>(distance);
    const int text_end = view.text_top + view.text_height;
    attrset(A_NORMAL);
    ui::scroll_rows(view.text_top, text_end - 1, shift);
    for (auto& tile : layout_pictures_) tile.row -= shift;
    std::erase_if(layout_pictures_, [&](const LayoutPicture& tile) { return tile.row < view.text_top || tile.row >= text_end; });
    // The vertical scroll bar shares these rows and moved with them.
    drawn_thumbs_[0] = drawn_thumbs_[1] = -1;
    const std::pair<int, int> uncovered = forward ? std::pair{text_end - shift, text_end} : std::pair{view.text_top, view.text_top - shift};
    ui::fill(uncovered.first, 0, uncovered.second - uncovered.first, COLS, ui::TEXT);
    return uncovered;
}

// Paint the sheets of paper, with their margins, on a black surface. Where black can't be told from
// the page, lines around it and a gray gap between pages do that work.
void Screen::draw_layout_background(const ui::ViewGeometry& view, int screen_top, int screen_end) {
    const auto& layout = editor_.layout();
    const auto& document = editor_.document();
    auto& pages = editor_.page_view();
    const size_t first_row = first_row_ + static_cast<size_t>(screen_top - view.text_top);
    const size_t last_row = first_row_ + static_cast<size_t>(screen_end - view.text_top);
    const auto desk = ui::desk_attribute();
    const int window_end = settings_.view.vertical_scroll ? view.window_left + view.window_width : COLS;
    const int origin = view.text_left - static_cast<int>(first_column_); // Where a sheet's cell 0 stands.
    const auto screen_row = [&](size_t row) { return view.text_top + static_cast<int>(row - first_row_); };
    // The part of rows `top` to `end` in view, or an empty range.
    const auto in_view = [&](size_t top, size_t end) {
        const size_t from = std::clamp(top, first_row, last_row);
        return std::pair{screen_row(from), static_cast<int>(std::clamp(end, from, last_row) - from)};
    };
    if (desk) ui::fill(screen_top, 0, screen_end - screen_top, window_end, *desk);
    else ui::fill(screen_top, 0, screen_end - screen_top, window_end, ui::TEXT);
    size_t row = first_row;
    while (row < last_row) {
        const auto& page = pages.at_row(row, document, layout);
        const size_t bottom = page.top + static_cast<size_t>(page.height + 1); // The sheet's last row.
        const size_t next = page.top + static_cast<size_t>(page.height + 4);
        const auto sheet = layout.sheet_span(layout.line(std::min(page.first, layout.line_count() - 1)).paragraph);
        const int left = std::clamp(origin + sheet.left, 0, window_end), end = std::clamp(origin + sheet.end, left, window_end);
        const auto [paper_top, paper_rows] = in_view(page.top, bottom + 1);
        if (desk) ui::fill(paper_top, left, paper_rows, end - left, ui::TEXT);
        else {
            attrset(ui::attribute(ui::BREAK));
            for (const size_t edge : {page.top, bottom})
                if (edge >= first_row && edge < last_row)
                    ui::put(screen_row(edge), left, std::u32string(static_cast<size_t>(end - left),
                                                                   from_utf8(ui::symbol(ui::Symbol::BorderSingle)).front()));
            const auto [side_top, side_rows] = in_view(page.top + 1, bottom);
            for (const int side : {origin + sheet.left, origin + sheet.end - 1})
                for (int line = 0; side >= 0 && side < window_end && line < side_rows; ++line)
                    ui::text(side_top + line, side, ui::symbol(ui::Symbol::BorderSide));
            const auto [gap_top, gap_rows] = in_view(bottom + 1, next);
            ui::fill(gap_top, 0, gap_rows, window_end, ui::BUTTON);
        }
        const auto number = page_number_mark(page, layout.widest_columns());
        if (!number.text.empty() && number.row >= first_row && number.row < last_row) {
            const std::string label = " " + number.text + " "; // A space on both sides.
            attrset(ui::attribute(ui::TEXT));
            for (int cell = 0; cell < static_cast<int>(label.size()); ++cell)
                if (const int column = origin + number.column - 1 + cell; column >= left && column < end)
                    ui::text(screen_row(number.row), column, label.substr(static_cast<size_t>(cell), 1));
        }
        if (next <= row || (pages.settled(layout) && page.next >= layout.line_count())) break;
        row = next;
    }
}

// Reuse existing furniture while supplying printed-page status and scroll totals.
void Screen::draw_layout_bars(const ui::ViewGeometry& view, bool everything) {
    if (settings_.view.horizontal_scroll) draw_horizontal_bar(view,editor_.layout().text_columns()+4,everything);
    if (settings_.view.ribbon) draw_ribbon(view, everything);
    if (settings_.view.window_borders) draw_title(view, everything);
    if (settings_.view.ruler) draw_ruler(view, everything);
    if (settings_.view.status_bar) {
        const size_t page = editor_.page_number();
        const std::string label = "Page " + std::to_string(page) + " of " +
            std::to_string(std::max(page, editor_.page_view().known_pages())) +
            "   Line " + std::to_string(editor_.line_on_page()) + "   Col " +
            std::to_string(editor_.column()) + "   Layout";
        if (everything || drawn_layout_status_ != label) {
            const auto style = ui::status_style_area(view.status_row, COLS);
            const int room = style.width ? style.left : COLS;
            ui::fill(view.status_row, 0, 1, everything ? COLS : room, ui::STATUS);
            attrset(ui::attribute(ui::STATUS));
            ui::text(view.status_row, 1, label, room - 2);
            drawn_layout_status_ = label;
        }
        draw_status_style(view, everything);
    }
    if (settings_.view.vertical_scroll) {
        const int total = static_cast<int>(ui::layout_scroll_rows(editor_,first_row_));
        const auto bounds = ui::vertical_bar_area(view.text_top,view.text_height,COLS);
        const auto thumb = ui::scroll_thumb(total, view.text_height, static_cast<int>(first_row_), view.text_height - 2);
        if (everything || thumb.offset != drawn_thumbs_[0] || thumb.length != drawn_thumbs_[1]) {
            drawn_thumbs_[0] = thumb.offset;
            drawn_thumbs_[1] = thumb.length;
            attrset(ui::attribute(ui::FRAME));
            mvvline(bounds.top, bounds.left, ACS_CKBOARD, view.text_height);
            mvaddch(bounds.top, bounds.left, ACS_UARROW);
            mvaddch(bounds.top + bounds.height - 1, bounds.left, ACS_DARROW);
            for (int cell = 0; cell < thumb.length; ++cell)
                mvaddch(bounds.top + 1 + thumb.offset + cell, bounds.left, ' ' | A_REVERSE);
        }
    }
    const std::string help = !help_override_.empty() ? help_override_ : !message_.empty() ? message_ :
        settings_.view.message_bar ? " Esc  Menus    Ctrl+L  Draft    Ctrl+S  Save    Ctrl+F  Search" : "";
    if ((settings_.view.message_bar || !help.empty()) && (everything || help != drawn_help_)) {
        ui::fill(view.message_row, 0, 1, COLS, ui::MESSAGE);
        attrset(ui::attribute(ui::MESSAGE));
        ui::text(view.message_row, 0, help, COLS);
    }
    drawn_help_ = help;
    attrset(A_NORMAL);
}

} // namespace ep
