// Drawing the bars around the page: ribbon, title, ruler, scroll bars and status bar.
#include "ui/screen_parts.hpp"

#include <algorithm>
#include <array>
#include <string>
#include <utility>

#include "core/utf8.hpp"
#include "core/style_sheet.hpp"
#include "ui/appearance.hpp"
#include "ui/mouse_furniture.hpp"

namespace ep {

// Whether a part must be drawn; remembers what it now shows.
template <typename Part>
static bool differs(Part& drawn, const Part& wanted, bool everything) {
    if (!everything && drawn == wanted) return false;
    drawn = wanted;
    return true;
}

int Screen::ribbon_font_width() const {
    return std::min(ui::width_of(font_label(printer_, editor_.current_display_format())) + 2,
                    std::clamp(COLS - 58, 15, 29)); // Leaves the alignment buttons their place.
}

void Screen::draw_ribbon(const ui::ViewGeometry& view, bool everything) {
    const FormatBytes current_format = editor_.current_display_format();
    const int alignment = paragraph_value(editor_.document().shown_para_format(editor_.cursor().paragraph), ParagraphField::Alignment);
    if (differs(drawn_ribbon_, printer_.name + '\n' + static_cast<char>('0' + alignment) + current_format, everything)) {
        const auto font = font_label(printer_, current_format);
        ui::fill(view.ribbon_row, 0, 1, COLS, ui::RIBBON);
        attrset(ui::attribute(ui::RIBBON));
        const int font_width = ribbon_font_width();
        const auto fields = ui::ribbon_fields(view.ribbon_row,font_width);
        ui::text(fields[0].top, fields[0].left, "Font");
        ui::fill(view.ribbon_row, 8, 1, font_width+1, ui::FIELD);
        attrset(ui::attribute(ui::FIELD));
        ui::text(view.ribbon_row, 9, font, font_width-2);
        ui::text(view.ribbon_row, 8+font_width, "▼");
        attrset(ui::attribute(ui::RIBBON));
        ui::text(fields[1].top, fields[1].left, "Size");
        const auto size_box = ui::ribbon_boxes(view.ribbon_row, font_width)[1];
        ui::fill(size_box.top, size_box.left, 1, size_box.width, ui::FIELD);
        attrset(ui::attribute(ui::FIELD));
        ui::text(size_box.top, size_box.left + 1, size_label(current_format), size_box.width - 3);
        ui::text(size_box.top, size_box.left + size_box.width - 1, "▼");
        if (ui::alignment_fits(font_width, COLS)) {
            const auto areas = ui::alignment_buttons(view.ribbon_row, COLS);
            for (int button = 0; button < 4; ++button) {
                const bool is_on = button == alignment;
                attrset(ui::attribute(is_on ? ui::BUTTON_SEL : ui::BUTTON) | (is_on ? A_BOLD : A_NORMAL));
                ui::text(view.ribbon_row, areas[button].left,
                         " " + ui::symbol(static_cast<ui::Symbol>(static_cast<int>(ui::Symbol::AlignLeft) + button)) + " ");
            }
        }
        if (COLS >= 36) {
            // Bold, italic and underline indicators at the right, lit when on.
            const CharacterField fields[] = {CharacterField::Bold, CharacterField::Italic, CharacterField::Underline};
            const char* labels[] = {" B ", " I ", " U "};
            const auto areas = ui::ribbon_buttons(view.ribbon_row, COLS);
            for (int indicator = 0; indicator < 3; ++indicator) {
                bool is_on = character_value(current_format, fields[indicator]);
                if (fields[indicator] == CharacterField::Underline)
                    is_on = is_on || character_value(current_format, CharacterField::DoubleUnderline);
                attrset(ui::attribute(is_on ? ui::BUTTON_SEL : ui::BUTTON) | (is_on ? A_BOLD : A_NORMAL));
                ui::text(view.ribbon_row, areas[indicator].left, labels[indicator]);
            }
        }
    }
}

void Screen::draw_title(const ui::ViewGeometry& view, bool everything) {
    const std::string title = base_name(editor_.filename()) + (editor_.modified() ? " *" : "");
    if (differs(drawn_title_, title, everything)) {
        ui::fill(view.window_top, 0, 1, COLS, ui::FRAME);
        attrset(ui::attribute(ui::FRAME));
        ui::text(view.window_top, std::max(1, (COLS-ui::width_of(title))/2), title, COLS-6);
        const auto close = ui::close_area(view.window_top, COLS);
        attrset(ui::attribute(ui::CLOSE_MARK) | A_BOLD);
        ui::text(close.top, close.left, " x ");
    }
}

void Screen::draw_ruler(const ui::ViewGeometry& view, bool everything) {
    const Layout& layout = editor_.layout();
    const int width = view.text_width;
    const size_t paragraph = editor_.cursor().paragraph;
    const std::pair<int, uint32_t> shown_for{layout.columns_for(paragraph), editor_.document().para_format_id(paragraph)};
    // In Layout the text stands inside the sheet's edge, in one of several columns: the ruler goes over it.
    const int column_left = !settings_.view.layout ? 0 :
        editor_.page_view().locate(editor_.cursor(), editor_.document(), layout).left;
    const bool moved = column_left != drawn_ruler_left_ || ruler_preview_ || drawn_ruler_preview_;
    drawn_ruler_left_ = column_left;
    drawn_ruler_preview_ = ruler_preview_.has_value();
    if (differs(drawn_ruler_, shown_for, everything || moved)) {
        auto ruler = ruler_text(shown_for.first, ruler_preview_ ? *ruler_preview_ : editor_.document().shown_para_format(paragraph));
        // Tab stops are drawn as line corners, as in Word; the only letters in the ruler's text are these marks.
        // A decimal stop keeps its D: there is no line character with a point on every system.
        for (auto& mark : ruler) {
            if (mark == U'L') mark = from_utf8(ui::symbol(ui::Symbol::BorderBottomLeft)).front();
            else if (mark == U'C') mark = from_utf8(ui::symbol(ui::Symbol::BorderJoinsAbove)).front();
            else if (mark == U'R') mark = from_utf8(ui::symbol(ui::Symbol::BorderBottomRight)).front();
        }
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
    const int height = view.text_height;
    const size_t page_width = static_cast<size_t>(layout.text_columns());
    // Scroll bars: right border (vertical) and bottom border (horizontal).
    if (settings.vertical_scroll && height >= 3) {
        const auto bounds = ui::vertical_bar_area(view.text_top,height,COLS);
        const int track = bounds.height - 2;
        const auto thumb = ui::scroll_thumb(static_cast<int>(std::max<size_t>(layout.last_known_rows(), 1)), height, static_cast<int>(first_row_), track);
        if (thumb.offset != drawn_thumbs_[0] || thumb.length != drawn_thumbs_[1]) {
            drawn_thumbs_[0] = thumb.offset;
            drawn_thumbs_[1] = thumb.length;
            attrset(ui::attribute(ui::FRAME));
            mvaddch(bounds.top, bounds.left, ACS_UARROW);
            mvaddch(bounds.top + bounds.height - 1, bounds.left, ACS_DARROW);
            mvvline(bounds.top + 1, bounds.left, ' ' | ui::attribute(ui::BUTTON), track);
            for (int cell = 0; cell < thumb.length; ++cell)
                mvaddch(bounds.top + 1 + thumb.offset + cell, bounds.left, ' ' | A_REVERSE);
        }
    }
    if (settings.horizontal_scroll) draw_horizontal_bar(view, static_cast<int>(page_width));
}

// One bar geometry serves Draft, Layout and pointer dragging.
void Screen::draw_horizontal_bar(const ui::ViewGeometry& view, int total, bool everything) {
    const int width = view.text_width;
    if (total > width && COLS >= 6) {
        const auto bounds = ui::horizontal_bar_area(view.window_bottom,COLS);
        const int bar_row = bounds.top;
        const int track = bounds.width - 2;
        const auto thumb = ui::scroll_thumb(total, width, static_cast<int>(first_column_), track);
        if (everything || thumb.offset != drawn_thumbs_[2] || thumb.length != drawn_thumbs_[3]) {
            drawn_thumbs_[2] = thumb.offset;
            drawn_thumbs_[3] = thumb.length;
            attrset(ui::attribute(ui::FRAME));
            mvaddch(bar_row, bounds.left, ACS_LARROW);
            mvaddch(bar_row, bounds.left+bounds.width-1, ACS_RARROW);
            mvhline(bar_row, bounds.left+1, ACS_CKBOARD, track);
            for (int cell = 0; cell < thumb.length; ++cell)
                mvaddch(bar_row, bounds.left+1 + thumb.offset + cell, ' ' | A_REVERSE);
        }
    }
}

// Word's own name for a style, or the remark where that name is only a number and the remark fits.
static std::string shown_style_name(int code, const StyleSheet* sheet, int width) {
    Style numbered;
    numbered.code = code;
    if (numbered.kind() != StyleKind::Paragraph) code = kNormalParagraphStyle; // The paragraph names no style.
    const auto name = style_name(code);
    const auto* style = sheet ? sheet->find(code) : nullptr;
    if (style && name.starts_with("Paragraph ") && !style->remark.empty() && static_cast<int>(style->remark.size()) <= width)
        return to_utf8(style->remark);
    return name.empty() ? "Style " + std::to_string(code) : name;
}

void Screen::draw_status_style(const ui::ViewGeometry& view, bool everything) {
    const auto area = ui::status_style_area(view.status_row, COLS);
    if (!area.width) return;
    const auto sheet = editor_.document().display_sheet();
    if (!differs(drawn_style_, std::pair<int, const void*>{editor_.paragraph_style_code(), sheet.get()}, everything)) return;
    const auto field = ui::status_style_box(area);
    attrset(ui::attribute(ui::STATUS));
    ui::text(area.top, area.left, "Style");
    ui::fill(field.top, field.left, 1, field.width, ui::FIELD);
    attrset(ui::attribute(ui::FIELD));
    ui::text(field.top, field.left + 1, shown_style_name(drawn_style_.first, sheet.get(), field.width - 3), field.width - 3);
    ui::text(field.top, field.left + field.width - 1, "▼");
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
        const auto style = ui::status_style_area(view.status_row, COLS);
        const int taken = style.width ? style.left + style.width : static_cast<int>(position_text.size()) + 1;
        const int printer_column = std::max(COLS - 2 - ui::width_of(printer_.name), taken + 1);
        const auto room = static_cast<size_t>(style.width ? style.left - 2 : std::max(COLS - 24, 0));
        position_text.resize(std::min(position_text.size(), room));
        // Moving the cursor changes only the numbers: replace those, with blanks for any that got shorter.
        const bool numbers_only = !everything && !other_printer && printer_column == drawn_printer_column_ &&
            position_text.size() <= drawn_position_size_ + 1;
        if (!numbers_only) ui::fill(view.status_row, 0, 1, COLS, ui::STATUS);
        const size_t shown_size = position_text.size();
        if (numbers_only) position_text.resize(std::max(shown_size, drawn_position_size_), U' ');
        attrset(ui::attribute(ui::STATUS));
        ui::put(view.status_row, 1, position_text);
        if (!numbers_only) {
            ui::text(view.status_row, printer_column, printer_.name, std::min(21, COLS - 1 - printer_column));
            draw_status_style(view, true);
        }
        drawn_position_size_ = shown_size;
        drawn_printer_column_ = printer_column;
    }
    draw_status_style(view, false);
}

}  // namespace ep
