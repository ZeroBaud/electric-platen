// Drawing the bars around the page: ribbon, title, ruler, scroll bars and status bar.
#include "ui/screen_parts.hpp"

#include <algorithm>
#include <array>
#include <string>
#include <utility>

#include "core/utf8.hpp"
#include "ui/appearance.hpp"

namespace ep {

// Whether a part must be drawn; remembers what it now shows.
template <typename Part>
static bool differs(Part& drawn, const Part& wanted, bool everything) {
    if (!everything && drawn == wanted) return false;
    drawn = wanted;
    return true;
}

void Screen::draw_ribbon(const ui::ViewGeometry& view, bool everything) {
    const FormatBytes current_format = editor_.current_format();
    if (differs(drawn_ribbon_, printer_.name + '\n' + current_format, everything)) {
        const auto font = font_label(printer_, current_format);
        ui::fill(view.ribbon_row, 0, 1, COLS, ui::RIBBON);
        attrset(ui::attribute(ui::RIBBON));
        ui::text(view.ribbon_row, 2, "Font");
        const int font_width = std::min(ui::width_of(font)+2, 29);
        ui::fill(view.ribbon_row, 8, 1, font_width+1, ui::FIELD);
        attrset(ui::attribute(ui::FIELD));
        ui::text(view.ribbon_row, 9, font, font_width-2);
        ui::text(view.ribbon_row, 8+font_width, "▼");
        attrset(ui::attribute(ui::RIBBON));
        ui::text(view.ribbon_row, 12+font_width, "Size");
        ui::fill(view.ribbon_row, 18+font_width, 1, 9, ui::FIELD);
        attrset(ui::attribute(ui::FIELD));
        ui::text(view.ribbon_row, 19+font_width, size_label(current_format), 7);
        if (COLS >= 36) {
            // Bold, italic and underline indicators at the right, lit when on.
            const CharacterField fields[] = {CharacterField::Bold, CharacterField::Italic, CharacterField::Underline};
            const char* labels[] = {" B ", " I ", " U "};
            const int columns_from_right[] = {14, 10, 6};
            for (int indicator = 0; indicator < 3; ++indicator) {
                bool is_on = character_value(current_format, fields[indicator]);
                if (fields[indicator] == CharacterField::Underline)
                    is_on = is_on || character_value(current_format, CharacterField::DoubleUnderline);
                attrset(ui::attribute(is_on ? ui::BUTTON_SEL : ui::BUTTON) | (is_on ? A_BOLD : A_NORMAL));
                ui::text(view.ribbon_row, COLS - columns_from_right[indicator], labels[indicator]);
            }
        }
    }
}

void Screen::draw_title(const ui::ViewGeometry& view, bool everything) {
    const std::string title = base_name(editor_.filename()) + (editor_.modified() ? " *" : "");
    if (differs(drawn_title_, title, everything)) {
        ui::fill(view.window_top, 0, 1, COLS, ui::FRAME);
        attrset(ui::attribute(ui::FRAME));
        ui::text(view.window_top, std::max(1, (COLS-ui::width_of(title))/2), title, COLS-2);
    }
}

void Screen::draw_ruler(const ui::ViewGeometry& view, bool everything) {
    const Layout& layout = editor_.layout();
    const int width = view.text_width;
    // Measure the actual page without implying editable tab stops or alignment controls.
    const size_t paragraph = editor_.cursor().paragraph;
    const std::pair<int, uint32_t> shown_for{layout.columns_for(paragraph), editor_.document().para_format_id(paragraph)};
    // In Layout the text stands inside the sheet's edge, in one of several columns: the ruler goes over it.
    const int column_left = !settings_.view.layout ? 0 :
        editor_.page_view().locate(editor_.line(), editor_.document(), layout).left;
    const bool moved = column_left != drawn_ruler_left_;
    drawn_ruler_left_ = column_left;
    if (differs(drawn_ruler_, shown_for, everything || moved)) {
        const auto ruler = ruler_text(shown_for.first, editor_.document().para_format(paragraph));
        ui::fill(view.ruler_row, view.text_left, 1, width, ui::RULER);
        attrset(ui::attribute(ui::RULER));
        const int start = column_left - static_cast<int>(first_column_); // Negative when scrolled sideways.
        const size_t hidden = static_cast<size_t>(std::max(0, -start));
        const int shown_left = std::max(0, start);
        if (hidden < ruler.size() && shown_left < width)
            ui::put(view.ruler_row, view.text_left + shown_left, ruler.substr(hidden, static_cast<size_t>(width - shown_left)));
    }
}

void Screen::draw_scroll_bars(const ui::ViewGeometry& view) {
    const auto& settings = settings_.view;
    const Layout& layout = editor_.layout();
    const int height = view.text_height, width = view.text_width;
    const size_t page_width = static_cast<size_t>(layout.widest_columns());
    // Scroll bars: right border (vertical) and bottom border (horizontal).
    if (settings.vertical_scroll && height >= 3) {
        const int track = height - 2;
        const auto thumb = ui::scroll_thumb(static_cast<int>(std::max<size_t>(layout.last_known_rows(), 1)), height, static_cast<int>(first_row_), track);
        if (thumb.offset != drawn_thumbs_[0] || thumb.length != drawn_thumbs_[1]) {
            drawn_thumbs_[0] = thumb.offset;
            drawn_thumbs_[1] = thumb.length;
            attrset(ui::attribute(ui::FRAME));
            mvaddch(view.text_top, COLS - 1, ACS_UARROW);
            mvaddch(view.text_top + height - 1, COLS - 1, ACS_DARROW);
            mvvline(view.text_top + 1, COLS - 1, ' ' | ui::attribute(ui::BUTTON), track);
            for (int cell = 0; cell < thumb.length; ++cell)
                mvaddch(view.text_top + 1 + thumb.offset + cell, COLS - 1, ' ' | A_REVERSE);
        }
    }
    if (settings.horizontal_scroll && page_width > static_cast<size_t>(width) && COLS >= 6) {
        const int bar_row = view.window_bottom;
        const int track = COLS - 4;
        const auto thumb = ui::scroll_thumb(static_cast<int>(page_width), width, static_cast<int>(first_column_), track);
        if (thumb.offset != drawn_thumbs_[2] || thumb.length != drawn_thumbs_[3]) {
            drawn_thumbs_[2] = thumb.offset;
            drawn_thumbs_[3] = thumb.length;
            attrset(ui::attribute(ui::FRAME));
            mvaddch(bar_row, 1, ACS_LARROW);
            mvaddch(bar_row, COLS - 2, ACS_RARROW);
            mvhline(bar_row, 2, ACS_CKBOARD, track);
            for (int cell = 0; cell < thumb.length; ++cell)
                mvaddch(bar_row, 2 + thumb.offset + cell, ' ' | A_REVERSE);
        }
    }
}

void Screen::draw_status_bar(const ui::ViewGeometry& view, bool everything) {
    const auto& settings = settings_.view;
    const Layout& layout = editor_.layout();
    // The page total may still be the last one known: settle_while_idle() sees to it.
    const std::array<size_t, 4> numbers{editor_.page_number(), std::max(layout.last_known_pages(), editor_.page_number()),
                                        editor_.line_on_page(), editor_.column()};
    const bool other_printer = differs(drawn_printer_, printer_.name, everything);
    if (differs(drawn_status_, numbers, everything) || other_printer) {
        std::u32string position_text;
        const auto add = [&](std::u32string_view label, size_t number) {
            position_text += label;
            for (const char digit : std::to_string(number)) position_text += static_cast<char32_t>(digit);
        };
        add(U"Page ", numbers[0]);
        add(U" of ", numbers[1]);
        if (settings.line_numbers) add(U"   │ Line ", numbers[2]);
        add(U"   Col ", numbers[3]);
        const int printer_column = std::max(COLS - 2 - ui::width_of(printer_.name), static_cast<int>(position_text.size()) + 2);
        const auto room = static_cast<size_t>(std::max(COLS - 24, 0));
        position_text.resize(std::min(position_text.size(), room));
        // Moving the cursor changes only the numbers: replace those, with blanks for any that got shorter.
        const bool numbers_only = !everything && !other_printer && printer_column == drawn_printer_column_ &&
            position_text.size() <= drawn_position_size_ + 1;
        if (!numbers_only) ui::fill(view.status_row, 0, 1, COLS, ui::STATUS);
        const size_t shown_size = position_text.size();
        if (numbers_only) position_text.resize(std::max(shown_size, drawn_position_size_), U' ');
        attrset(ui::attribute(ui::STATUS));
        ui::put(view.status_row, 1, position_text);
        if (!numbers_only) ui::text(view.status_row, printer_column, printer_.name, 21);
        drawn_position_size_ = shown_size;
        drawn_printer_column_ = printer_column;
    }
}

}  // namespace ep
