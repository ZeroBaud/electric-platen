// Drawing the editor screen: the document page, and the bars around it.
// Only what changed since the last time is drawn again.
#include "ui/screen_parts.hpp"

#include <algorithm>
#include <filesystem>
#include <vector>

#include "core/file_browser.hpp"
#include "core/picture_file.hpp"
#include "core/utf8.hpp"

namespace ep {

// Where the label belongs: at the page's right end or centred in the visible part.
enum class LabelPlace { Right, Middle };

// Build a rule in page coordinates so clipping and sideways scrolling agree.
static std::u32string rule_with_label(char32_t line_char, const std::string& label_text, size_t page_width,
                               LabelPlace place, size_t first_column, int visible_columns) {
    // Leave three rule cells after a label placed near the right end.
    constexpr size_t kLineAfterLabel = 3;
    const std::u32string label = from_utf8(" " + label_text + " ");
    std::u32string rule(std::max(page_width, label.size() + kLineAfterLabel), line_char);
    size_t label_at = rule.size() - label.size() - kLineAfterLabel;
    if (place == LabelPlace::Middle) {
        // Section labels must stay readable on a narrow, sideways-scrolled
        // screen. Reserve enough rule even if the viewport is near the page end.
        rule.resize(std::max(rule.size(), first_column + label.size()), line_char);
        const size_t shown_width = std::min(rule.size() - first_column,
                                           static_cast<size_t>(std::max(visible_columns, 1)));
        label_at = first_column + (shown_width > label.size() ? (shown_width - label.size()) / 2 : 0);
    }
    return rule.replace(label_at, label.size(), label);
}

// Describe the section that follows, or the section ending at the end of the document.
static std::string section_label(const SectionStart& section) {
    if (section.is_empty) return "End of section " + std::to_string(section.number - 1);
    return "Section " + std::to_string(section.number) + ": " + std::to_string(section.columns) +
           (section.columns == 1 ? " column" : " columns");
}

// The terminal attributes that come closest to a character's formatting.
static int screen_attributes(const FormatBytes& char_format) {
    auto has = [&](CharacterField field) { return character_value(char_format, field) != 0; };
    ui::Pair pair = ui::TEXT;
    if (!ui::monochrome_theme()) {
        switch (character_kind(char_format)) {
            case CharacterKind::Normal: break;
            case CharacterKind::Italic: pair = ui::FORMAT_ITALIC; break;
            case CharacterKind::DoubleUnderline: pair = ui::FORMAT_DOUBLE_UNDERLINE; break;
            case CharacterKind::Strike: pair = ui::FORMAT_STRIKE; break;
            case CharacterKind::CapitalsBaseline: pair = ui::FORMAT_CAPITALS_BASELINE; break;
            case CharacterKind::Hidden: pair = ui::FORMAT_HIDDEN; break;
            case CharacterKind::Combination: pair = ui::FORMAT_COMBINATION; break;
        }
    }
    if (!ui::monochrome_theme())
        pair = ui::formatting_pair(pair, has(CharacterField::Bold), has(CharacterField::Underline));
    int attributes = ui::attribute(pair);
    if (has(CharacterField::Bold)) attributes |= A_BOLD;
    if (has(CharacterField::Italic)) {
#ifdef A_ITALIC
        attributes |= (termattrs() & A_ITALIC) ? A_ITALIC : (!ui::monochrome_theme() ? A_NORMAL : A_UNDERLINE);
#else
        if (ui::monochrome_theme()) attributes |= A_UNDERLINE;
#endif
    }
    if (has(CharacterField::Underline) || has(CharacterField::DoubleUnderline) ||
        (ui::monochrome_theme() && has(CharacterField::Strike)))
        attributes |= A_UNDERLINE;
    // Without colour, keep the dim approximation for text the terminal can't draw.
    if (ui::monochrome_theme() && (has(CharacterField::Hidden) || has(CharacterField::SmallCapitals) ||
                          has(CharacterField::Baseline)))
        attributes |= A_DIM;
    return attributes;
}

// Text formatted as capitals shows as capitals; the document keeps the letters typed.
static char32_t with_capitals(char32_t character, const FormatBytes& char_format) {
    const bool capitals = character_value(char_format, CharacterField::Capitals) ||
                          character_value(char_format, CharacterField::SmallCapitals);
    return capitals && character >= U'a' && character <= U'z' ? character - (U'a' - U'A') : character;
}

// Whether two lines look alike as far as their shape goes, whatever their page. Where they
// start in the paragraph can't be seen, and moves for all lines below a typed letter.
static bool same_arrangement(const Line& line, const Line& other) {
    return line.length == other.length && line.last == other.last &&
        line.footnotes == other.footnotes && line.blank == other.blank && line.origin == other.origin &&
        line.outside == other.outside && line.border_rule == other.border_rule && line.picture_row == other.picture_row &&
        line.picture_height == other.picture_height && line.picture_width == other.picture_width &&
        line.columns == other.columns;
}

bool Screen::RowPicture::same_as(const RowPicture& other) const {
    if (kind != other.kind || kind == Unknown) return false;
    if (kind == Empty) return true;
    if (page_number != other.page_number) return false;
    if (kind == PageRule) return true;
    // The checksum, not the stamp: typing at the end of a paragraph leaves its first lines as they were.
    return content == other.content && paragraph_format == other.paragraph_format && section_width == other.section_width && selected_from == other.selected_from &&
        selected_to == other.selected_to && mark_selected == other.mark_selected && same_arrangement(line, other.line);
}

bool Screen::row_unchanged(size_t row, size_t line_index, const RowPicture& drawn) const {
    const Layout& layout = editor_.layout();
    if (line_index >= layout.line_count()) return drawn.kind == RowPicture::Empty;
    const Line& line = layout.line(line_index);
    if (row != layout.row_of(line_index)) return drawn.kind == RowPicture::PageRule && drawn.page_number == line.page_number;
    const Document& document = editor_.document();
    // Fields, selections and section rules can change without their paragraph changing.
    return drawn.kind == RowPicture::Text && drawn.stamp == document.stamp(line.paragraph) &&
        !layout.has_fields(line.paragraph) && !document.section_breaks(line.paragraph) &&
        !drawn.mark_selected && drawn.selected_from == drawn.selected_to && !editor_.has_selection() &&
        drawn.section_width == layout.columns_for(line.paragraph) && line.start == drawn.line.start &&
        same_arrangement(line, drawn.line);
}

Screen::RowPicture Screen::picture_of(size_t row, size_t line_index, const RowPicture& drawn, const Line* fragment) const {
    const Layout& layout = editor_.layout();
    RowPicture picture;
    if (line_index >= layout.line_count()) {
        picture.kind = RowPicture::Empty;
        return picture;
    }
    const Line& line = fragment ? *fragment : layout.line(line_index);
    if (row != layout.row_of(line_index)) {
        picture.kind = RowPicture::PageRule;
        picture.page_number = line.page_number;
        return picture;
    }
    const Document& document = editor_.document();
    picture.kind = RowPicture::Text;
    picture.stamp = document.stamp(line.paragraph);
    picture.paragraph_format = document.para_format_id(line.paragraph);
    picture.section_width = layout.columns_for(line.paragraph);
    if (layout.has_fields(line.paragraph)) picture.page_number = line.page_number;
    picture.line = line;
    // A clock changes without its paragraph changing, so its text is always looked at.
    const bool fields = layout.has_fields(line.paragraph);
    // After scrolling, the same line was drawn on another row: its checksum still counts.
    const auto same_text = [&](const RowPicture& earlier) {
        return earlier.kind == RowPicture::Text && earlier.stamp == picture.stamp && earlier.line.start == line.start &&
            earlier.line.length == line.length;
    };
    const RowPicture* known = nullptr;
    if (!fields && same_text(drawn)) known = &drawn;
    if (!fields && !known) {
        const auto found = std::find_if(drawn_rows_.begin(), drawn_rows_.end(), same_text);
        if (found != drawn_rows_.end()) known = &*found;
    }
    const char32_t first_character = line.length ? document[line.paragraph][line.start] : U' ';
    if (line.blank) picture.content = 0; // Borders and spacing show none of the paragraph's text.
    else if (line.length && is_section_break(first_character)) {
        // A section line shows a label instead, which also depends on text elsewhere.
        const auto section = document.section_after({line.paragraph, line.start});
        picture.content = static_cast<uint32_t>(section.number * 2 + (section.is_empty ? 1 : 0)) << 8 | static_cast<uint32_t>(section.columns & 255);
    } else if (known) picture.content = known->content;
    else {
        // FNV-1a over whole values: a multiplication by its published 32-bit prime.
        constexpr uint32_t start_value = 2166136261u, prime = 16777619u;
        uint32_t checksum = start_value;
        const char32_t* characters = document[line.paragraph].data() + line.start;
        const uint32_t* formats = document.char_format_ids(line.paragraph).data() + line.start;
        // Neighbours nearly always share their formatting, so only a change of it is added, with its place.
        uint32_t format = 0;
        for (size_t index = 0; index < line.length; ++index) {
            if (formats[index] != format) {
                format = formats[index];
                checksum = ((checksum ^ static_cast<uint32_t>(index)) * prime ^ format) * prime;
            }
            checksum = (checksum ^ characters[index]) * prime;
        }
        for (size_t index = 0; fields && index < line.length; ++index)
            if (is_shown_field(characters[index]))
                for (const char32_t shown : layout.field_text(characters[index],
                         layout.field_value(document, {line.paragraph, line.start + index}, line.page_number)))
                    checksum = (checksum ^ shown) * prime;
        picture.content = checksum;
    }
    if (const auto selection = editor_.selection()) {
        // Clip the selection to this line's own characters.
        const auto clip = [&](Position place) {
            if (place.paragraph != line.paragraph) return place.paragraph < line.paragraph ? size_t(0) : line.length;
            return std::clamp(place.offset, line.start, line.start + line.length) - line.start;
        };
        picture.selected_from = clip(selection->first);
        picture.selected_to = clip(selection->second);
        // An empty clip looks the same wherever the selection is.
        if (picture.selected_from >= picture.selected_to) picture.selected_from = picture.selected_to = 0;
        // A picture's box holds no characters of its own: it is highlighted with its paragraph's first one.
        const size_t mark = line.picture_row ? 0 : document[line.paragraph].size();
        picture.mark_selected = (line.last || line.picture_row) && editor_.selected({line.paragraph, mark});
    }
    return picture;
}

// A folder is slow to read on a floppy, so remember the last answer until another file is opened.
bool Screen::picture_file_found(const std::string& name) {
    const std::string wanted = editor_.filename() + "\n" + name;
    if (wanted == picture_looked_up_) return picture_found_;
    picture_looked_up_ = wanted;
    picture_found_ = false;
    std::error_code error;
    const auto path = picture_link_path(name, editor_.filename());
    // DOS file names match without ASCII letter case. Picture bytes are never opened.
    for (std::filesystem::directory_iterator entry(containing_folder(path), error), end; !error && entry != end; entry.increment(error))
        if (folded_name(entry->path().filename().string()) == folded_name(path.filename().string())) picture_found_ = true;
    return picture_found_;
}

// Rules have no formatting of their own; the colour says which kind it is.
constexpr char32_t kSingleLine = U'\u2500'; // CP437 horizontal line for page breaks

constexpr char32_t kDoubleLine = U'\u2550'; // CP437 double line for section breaks

// The characters of one line, written in runs that share a colour.
void Screen::draw_text_line(int screen_row, const Line& line, const RowPicture& picture) {
    const auto view = geometry();
    const auto& settings = settings_.view;
    const auto& document = editor_.document();
    const auto& stored = document[line.paragraph];
    const size_t right_edge = first_column_ + static_cast<size_t>(view.text_width);
    std::u32string run;          // waiting to be written, all with run_attributes
    size_t run_column = 0;       // page column of its first cell
    int run_attributes = 0;
    const auto flush = [&] {
        if (run.empty()) return;
        attrset(run_attributes);
        ui::put(screen_row, view.text_left + static_cast<int>(run_column - first_column_), run);
        run.clear();
    };
    const auto add_cell = [&](size_t column, char32_t character, int attributes) {
        // Accents and wide letters may not advance by one cell: give each its own place.
        const bool plain = character < 0x300 || (character >= 0x2000 && character < 0x2c00);
        if (!run.empty() && (attributes != run_attributes || column != run_column + run.size() || !plain)) flush();
        if (run.empty()) {
            run_column = column;
            run_attributes = attributes;
        }
        run.push_back(character);
        if (!plain) flush();
    };
    // Neighbouring characters nearly always share their formatting, so it is looked up once for all of them.
    uint32_t known_format = 0;
    bool have_format = false, field_format = false, capitals = false;
    int format_attributes = 0;
    const FormatBytes* char_format = nullptr;
    // Ordinary text is copied straight across, a run of equal formatting at a time.
    // This is most of what the screen ever draws, so it must stay quick on a 386.
    const char32_t* characters = stored.data() + line.start;
    const uint32_t* formats = document.char_format_ids(line.paragraph).data() + line.start;
    const auto copy_plain = [&](size_t index) {
        const size_t column = line.origin + index;
        if (!line.columns.empty() || column < first_column_ || field_format || capitals) return size_t(0);
        const bool selected = index >= picture.selected_from && index < picture.selected_to;
        size_t end = std::min(line.length, right_edge - line.origin);
        if (selected) end = std::min(end, picture.selected_to);
        else if (index < picture.selected_from) end = std::min(end, picture.selected_from);
        const char32_t first_plain = settings.spaces ? U'!' : U' ';
        size_t at = index;
        while (at < end && formats[at] == known_format && characters[at] >= first_plain && characters[at] < 127) ++at;
        if (at == index) return size_t(0);
        flush();
        attrset(selected ? format_attributes | A_REVERSE : format_attributes);
        ui::put_plain(screen_row, view.text_left + static_cast<int>(column - first_column_), characters + index, static_cast<int>(at - index));
        return at - index;
    };
    for (size_t index = 0; index < line.length; ++index) {
        const size_t column = line.columns.empty() ? line.origin + index : line.columns[index];
        const size_t next_column = line.columns.empty() ? column + 1 : line.columns[index + 1];
        if (next_column <= first_column_) continue;
        if (column >= right_edge) break;
        const size_t offset = line.start + index;
        const char32_t character = stored[offset];
        const uint32_t format_id = document.char_format_id(line.paragraph, offset);
        if (!have_format || format_id != known_format) {
            have_format = true;
            known_format = format_id;
            char_format = &document.shown_char_format(line.paragraph, offset);
            field_format = is_field(*char_format);
            capitals = with_capitals(U'a', *char_format) != U'a';
            format_attributes = screen_attributes(*char_format);
        }
        if (const size_t copied = copy_plain(index)) {
            index += copied - 1;
            continue;
        }
        int attributes = format_attributes;
        if (index >= picture.selected_from && index < picture.selected_to) attributes |= A_REVERSE;
        if (field_format && is_shown_field(character)) {
            // A field shows its value, shaded to tell it from typed text.
            const auto shown = editor_.layout().field_text(character, editor_.layout().field_value(document, {line.paragraph, offset}, line.page_number));
            for (size_t cell = std::max(column, first_column_); cell < std::min(next_column, right_edge); ++cell)
                add_cell(cell, cell - column < shown.size() ? shown[cell - column] : U' ', attributes);
            flush();
            if (is_note_number(character)) continue; // Its raised look already sets it apart.
            const size_t first = std::max(column, first_column_), last = std::min(next_column, right_edge);
            ui::paragraph_shade(screen_row, view.text_left + static_cast<int>(first - first_column_), static_cast<int>(last - first), 10);
            continue;
        }
        // Letters, digits and marks are drawn as they are; only the rest have stand-ins.
        const bool as_is = !field_format && !capitals && character > U' ' && character < 127;
        const char32_t shown = as_is ? character : with_capitals(display_char(character, field_format, settings), *char_format);
        if (next_column == column + 1) {
            add_cell(column, shown, attributes);
            continue;
        }
        char32_t gap = U' ';
        if (character == U'\t') {
            for (const auto& stop : paragraph_layout_of(line.paragraph).tabs) {
                constexpr int twips_per_cell = 144; // Ten terminal cells per inch.
                const size_t stop_column = static_cast<size_t>((stop.position + twips_per_cell / 2) / twips_per_cell);
                if (stop.kind == ParagraphLayout::BarTab || stop_column <= column) continue;
                static const std::u32string leaders = U" .-_";
                if (stop_column >= next_column && stop.leader < leaders.size()) gap = leaders[stop.leader];
                break;
            }
        }
        for (size_t cell = std::max(column, first_column_); cell < std::min(next_column, right_edge); ++cell)
            add_cell(cell, cell == column ? shown : gap, attributes);
    }
    flush();
}

void Screen::draw_row(int window_row, const RowPicture& picture, size_t line_index) {
    const auto view = geometry();
    const auto& settings = settings_.view;
    const int width = view.text_width;
    const int screen_row = view.text_top + window_row;
    const Layout& layout = editor_.layout();
    const auto& document = editor_.document();
    // In Layout view a rule belongs to one column; in Draft it spans the whole page.
    const size_t page_width = static_cast<size_t>(column_geometry_ ? picture.section_width : layout.widest_columns());
    // Clear what was here, leaving the scroll bar's column alone.
    ui::fill(screen_row, 0, 1, settings.vertical_scroll ? COLS - 1 : COLS, ui::TEXT);
    if (settings.window_borders) {
        attrset(ui::attribute(ui::TEXT));
        ui::text(screen_row, 0, picture.kind == RowPicture::Text && picture.line.running ?
            (picture.line.running & 1 ? "F" : "H") : ui::symbol(ui::Symbol::LeftEdge));
    }
    if (picture.kind == RowPicture::Empty) return;
    // Clip page coordinates to the visible window without changing selection attributes.
    const auto draw_rule = [&](const std::u32string& rule, int attributes) {
        attrset(attributes);
        if (first_column_ < rule.size()) ui::put(screen_row, view.text_left, rule.substr(first_column_, static_cast<size_t>(width)));
    };
    if (picture.kind == RowPicture::PageRule) {
        draw_rule(rule_with_label(kSingleLine, "page " + std::to_string(picture.page_number), page_width,
                                  LabelPlace::Right, first_column_, width), ui::attribute(ui::BREAK));
        return;
    }
    const Line& line = picture.line;
    const auto& decoration = paragraph_layout_of(line.paragraph);
    const int section_width = picture.section_width;
    constexpr int twips_per_cell = 144; // Ten fixed screen cells per inch.
    const int border_left = std::clamp((decoration.left + twips_per_cell/2)/twips_per_cell, 0, section_width-1);
    const int border_right = std::max(border_left + 1, section_width - (decoration.right + twips_per_cell/2)/twips_per_cell);
    // Side strokes occupy the neighbouring cells, never the wrapping area.
    // Clip decorations with the same document origin as their text.
    const auto stroke = [&](int column, ui::Symbol glyph) {
        const int visible = column - static_cast<int>(first_column_);
        if (visible >= -1 && visible < width) ui::text(screen_row, view.text_left + visible, ui::symbol(glyph), 1);
    };
    const bool left_side = !line.outside && (decoration.border_sides & ParagraphLayout::BorderLeft);
    const bool right_side = !line.outside && (decoration.border_sides & ParagraphLayout::BorderRight);
    if (line.border_rule || left_side || right_side) {
        const bool doubled = decoration.border_style == ParagraphLayout::DoubleLine;
        const bool solid = decoration.border_style == ParagraphLayout::SolidBlock;
        const auto horizontal = doubled ? ui::Symbol::BorderDouble :
            solid ? (line.border_rule == ParagraphLayout::BorderAbove ? ui::Symbol::HalfLower : ui::Symbol::HalfUpper) : ui::Symbol::BorderSingle;
        const auto vertical = doubled ? ui::Symbol::BorderDoubleSide :
            solid ? ui::Symbol::BorderBlock : ui::Symbol::BorderSide;
        attrset(ui::border_attribute(decoration.border_color) | (decoration.border_style == ParagraphLayout::BoldLine ? A_BOLD : A_NORMAL));
        if (line.border_rule) {
            const int first = std::max(border_left, static_cast<int>(first_column_));
            const int last = std::min(border_right, static_cast<int>(first_column_) + width);
            if (last > first)
                ui::put(screen_row, view.text_left + first - static_cast<int>(first_column_),
                        std::u32string(static_cast<size_t>(last - first), from_utf8(ui::symbol(horizontal)).front()));
            // The lines of a table's columns join the frame around it.
            const bool above = line.border_rule == ParagraphLayout::BorderAbove;
            for (const auto& stop : decoration.tabs)
                if (const int column = (stop.position + twips_per_cell/2)/twips_per_cell;
                    stop.kind == ParagraphLayout::BarTab && !solid && column >= first && column < last)
                    stroke(column, doubled ? (above ? ui::Symbol::BorderDoubleJoinsBelow : ui::Symbol::BorderDoubleJoinsAbove) :
                        (above ? ui::Symbol::BorderJoinsBelow : ui::Symbol::BorderJoinsAbove));
        }
        if (left_side) stroke(border_left - 1, vertical);
        if (right_side) stroke(border_right, vertical);
        if (line.border_rule && !solid) {
            const bool above = line.border_rule == ParagraphLayout::BorderAbove;
            if (left_side)
                stroke(border_left - 1, doubled ? (above ? ui::Symbol::BorderDoubleTopLeft : ui::Symbol::BorderDoubleBottomLeft) :
                    (above ? ui::Symbol::BorderTopLeft : ui::Symbol::BorderBottomLeft));
            if (right_side)
                stroke(border_right, doubled ? (above ? ui::Symbol::BorderDoubleTopRight : ui::Symbol::BorderDoubleBottomRight) :
                    (above ? ui::Symbol::BorderTopRight : ui::Symbol::BorderBottomRight));
        }
    }
    // Apply surface colour after text so its selection and emphasis survive.
    const auto shade_row = [&] {
        if (line.outside) return;
        // Side strokes stand one cell outside the text; shade only as far as they do.
        const int first = std::max(border_left - (left_side ? 1 : 0), static_cast<int>(first_column_));
        const int last = std::min(border_right + (right_side ? 1 : 0), static_cast<int>(first_column_) + width);
        if (last > first) ui::paragraph_shade(screen_row, view.text_left + first - static_cast<int>(first_column_),
                                              last - first, decoration.shading, decoration.shading_color);
    };
    if (line.picture_row) {
        const RowPicture& row_picture = picture;
        const auto picture = picture_place(document, line.paragraph);
        if (!picture) return;
        const size_t box_width = line.picture_width;
        std::u32string content(box_width, U' ');
        const bool top = line.picture_row == 1;
        const bool bottom = line.picture_row == line.picture_height;
        if (top || bottom) {
            const auto stroke = from_utf8(ui::symbol(ui::Symbol::BorderSingle));
            content.assign(box_width, stroke.front());
            if (box_width) content.front() = from_utf8(ui::symbol(top ? ui::Symbol::BorderTopLeft : ui::Symbol::BorderBottomLeft)).front();
            if (box_width > 1) content.back() = from_utf8(ui::symbol(top ? ui::Symbol::BorderTopRight : ui::Symbol::BorderBottomRight)).front();
        } else if (box_width) {
            content.front() = content.back() = from_utf8(ui::symbol(ui::Symbol::BorderSide)).front();
            std::u32string label;
            const size_t middle = line.picture_height / 2;
            if (line.picture_row == middle) label = U"«" + picture->name + U"»";
            if (line.picture_row == middle + 1) label = picture->size;
            // Directory entries are compared by name; picture bytes are never opened.
            if (line.picture_row == middle + 2) {
                if (!picture_file_found(to_utf8(picture->name))) label = U"file not found";
            }
            if (box_width > 2) {
                label.resize(std::min(label.size(), box_width - 2));
                content.replace((box_width - label.size()) / 2, label.size(), label);
            }
        }
        content.insert(0, line.origin, U' ');
        draw_rule(content, ui::attribute(ui::TEXT) | (row_picture.mark_selected ? A_REVERSE : A_NORMAL));
        return;
    }
    if (line.blank) { shade_row(); return; }
    if (line.footnotes) {
        draw_rule(rule_with_label(kSingleLine, "Footnotes", page_width, LabelPlace::Middle, first_column_, width),
                  ui::attribute(ui::BREAK));
        return;
    }
    if (line.length && is_break(document[line.paragraph][line.start])) {
        const Position position{line.paragraph, line.start};
        const int selected = editor_.selected(position) ? A_REVERSE : A_NORMAL;
        if (is_section_break(document[line.paragraph][line.start])) {
            std::string label = section_label(document.section_after(position));
            // A narrow column has room for the section's number only.
            constexpr size_t rule_around_label = 4;
            if (label.size() + rule_around_label > page_width) label = label.substr(0, label.find(':'));
            draw_rule(rule_with_label(kDoubleLine, label, page_width,
                                      LabelPlace::Middle, first_column_, width), ui::attribute(ui::SECTION_BREAK) | selected);
        } else
            draw_rule(rule_with_label(kSingleLine, "page break", page_width, LabelPlace::Right, first_column_, width),
                      ui::attribute(ui::USER_BREAK) | selected);
        return;
    }
    draw_text_line(screen_row, line, picture);
    // The space a line was wrapped at hangs over the box's right side, so that goes on last.
    if (right_side && !line.border_rule) {
        attrset(ui::border_attribute(decoration.border_color) | (decoration.border_style == ParagraphLayout::BoldLine ? A_BOLD : A_NORMAL));
        stroke(border_right, decoration.border_style == ParagraphLayout::DoubleLine ? ui::Symbol::BorderDoubleSide :
            decoration.border_style == ParagraphLayout::SolidBlock ? ui::Symbol::BorderBlock : ui::Symbol::BorderSide);
    }
    // Bar stops are decorations at fixed column coordinates, never cursor positions.
    for (const auto& stop : paragraph_layout_of(line.paragraph).tabs) {
        constexpr int twips_per_cell = 144;
        const size_t column = static_cast<size_t>((stop.position + twips_per_cell / 2) / twips_per_cell);
        if (stop.kind == ParagraphLayout::BarTab && column >= first_column_ && column < first_column_ + static_cast<size_t>(width)) {
            attrset(ui::attribute(ui::TEXT));
            ui::text(screen_row, view.text_left + static_cast<int>(column - first_column_), ui::symbol(ui::Symbol::BorderSide), 1);
        }
    }
    // Paragraph marks occupy the existing end position, never a new layout cell.
    // The pilcrow is CP437 screen glyph 20; it is never inserted into the document.
    const size_t mark_column = column_geometry_ ? (line.columns.empty() ? line.origin + line.length : line.columns.back()) :
        layout.screen_column(line_index, line.start + line.length);
    if (line.last && (settings.paragraph_marks || picture.mark_selected) &&
        mark_column >= first_column_ && mark_column - first_column_ < static_cast<size_t>(width)) {
        attrset(ui::attribute(ui::TEXT) | (picture.mark_selected ? A_REVERSE : A_NORMAL));
        ui::text(screen_row, view.text_left + static_cast<int>(mark_column - first_column_),
                 settings.paragraph_marks ? "¶" : " ", 1);
    }
    shade_row();
}

// Scrolling, or a new line, moves rows without changing them. Moving is much
// cheaper than drawing on a slow computer.
const ParagraphLayout& Screen::paragraph_layout_of(size_t paragraph) const {
    const FormatBytes& format = editor_.document().shown_para_format(paragraph);
    if (format != known_layout_format_) {
        known_layout_format_ = format;
        known_layout_ = paragraph_layout(format);
    }
    return known_layout_;
}

// Move the rows first to last on the screen, up when shift is positive, and note what each now shows.
void Screen::move_drawn_rows(int first, int last, int text_top, int shift) {
    attrset(A_NORMAL);
    ui::scroll_rows(text_top + first, text_top + last, shift);
    // Note what each row now shows, taking them in the order that overwrites none too early.
    const int step = shift > 0 ? 1 : -1;
    for (int row = step > 0 ? first : last; row >= first && row <= last; row += step) {
        const int source = row + shift;
        const bool inside = source >= first && source <= last;
        drawn_rows_[static_cast<size_t>(row)] = inside ? std::move(drawn_rows_[static_cast<size_t>(source)]) : RowPicture();
    }
    // The vertical scroll bar shares these rows and moved with them.
    drawn_thumbs_[0] = drawn_thumbs_[1] = -1;
}
// When the window has moved over the text by a few lines, move what is already drawn along with it.
void Screen::shift_scrolled_rows(int text_top) {
    constexpr size_t farthest = 3; // one key or wheel step; paging draws nearly everything anyway
    const bool forward = first_row_ > drawn_first_row_;
    const size_t distance = forward ? first_row_ - drawn_first_row_ : drawn_first_row_ - first_row_;
    if (!distance || distance > farthest || drawn_rows_.size() < farthest * 2) return;
    move_drawn_rows(0, static_cast<int>(drawn_rows_.size()) - 1, text_top,
                    forward ? static_cast<int>(distance) : -static_cast<int>(distance));
}
void Screen::shift_drawn_rows(const std::vector<RowPicture>& wanted, int first, int last, int text_top) {
    while (first < last && drawn_rows_[static_cast<size_t>(first)].same_as(wanted[static_cast<size_t>(first)])) ++first;
    while (last > first && drawn_rows_[static_cast<size_t>(last)].same_as(wanted[static_cast<size_t>(last)])) --last;
    constexpr int fewest_rows = 4;  // less than this is as quick to draw
    constexpr int farthest = 3;     // rows that one key or line can move the text
    const int changed = last - first + 1;
    if (changed < fewest_rows) return;
    int best_shift = 0, best_matches = 0;
    for (int shift = -farthest; shift <= farthest; ++shift) {
        if (!shift) continue;
        int matches = 0;
        for (int row = std::max(first, first - shift); row <= std::min(last, last - shift); ++row) {
            const auto& picture = wanted[static_cast<size_t>(row)];
            if (picture.kind == RowPicture::Text && drawn_rows_[static_cast<size_t>(row + shift)].same_as(picture)) ++matches;
        }
        if (matches > best_matches) { best_matches = matches; best_shift = shift; }
    }
    if (best_matches * 2 < changed) return;
    move_drawn_rows(first, last, text_top, best_shift);
}

void Screen::draw_page(const ui::ViewGeometry& view, bool everything) {
    const Layout& layout = editor_.layout();
    const int height = view.text_height;
    // Which line each window row shows. Beyond the end of the document it is no line at all.
    size_t line_index = layout.line_at_row(first_row_);
    auto& line_indexes = row_lines_;
    line_indexes.resize(static_cast<size_t>(height));
    for (size_t window_row = 0; window_row < line_indexes.size(); ++window_row) {
        if (line_index < layout.line_count() && layout.row_of(line_index) < first_row_ + window_row) ++line_index;
        line_indexes[window_row] = line_index;
    }
    // After scrolling a few lines, the rows still in view only need moving. Each is
    // still checked below, so a wrong guess here costs time but never shows wrong text.
    if (!everything) shift_scrolled_rows(view.text_top);
    drawn_first_row_ = first_row_;
    // Most keys change one or two rows, so find those first and leave the rest alone.
    auto& changed = changed_rows_;
    changed.clear();
    for (size_t window_row = 0; window_row < line_indexes.size(); ++window_row)
        if (everything || !row_unchanged(first_row_ + window_row, line_indexes[window_row], drawn_rows_[window_row]))
            changed.push_back(window_row);
    const auto draw_if_different = [&](size_t window_row, const RowPicture& picture) {
        if (!drawn_rows_[window_row].same_as(picture))
            draw_row(static_cast<int>(window_row), picture, line_indexes[window_row]);
    };
    constexpr size_t worth_shifting = 4; // With fewer changed rows, nothing has moved.
    if (changed.size() < worth_shifting) {
        for (const size_t window_row : changed) {
            RowPicture picture = picture_of(first_row_ + window_row, line_indexes[window_row], drawn_rows_[window_row]);
            draw_if_different(window_row, picture);
            drawn_rows_[window_row] = std::move(picture);
        }
    } else {
        // Rows above the first change and below the last stay out of it altogether.
        const size_t first = changed.front(), last = changed.back();
        auto& wanted = wanted_rows_;
        wanted.resize(line_indexes.size());
        for (size_t window_row = first; window_row <= last; ++window_row)
            wanted[window_row] = picture_of(first_row_ + window_row, line_indexes[window_row], drawn_rows_[window_row]);
        if (!everything) shift_drawn_rows(wanted, static_cast<int>(first), static_cast<int>(last), view.text_top);
        for (size_t window_row = first; window_row <= last; ++window_row) {
            draw_if_different(window_row, wanted[window_row]);
            drawn_rows_[window_row] = std::move(wanted[window_row]);
        }
    }
}

void Screen::draw_base() {
    const auto view = geometry();
    const auto& settings = settings_.view;
    const Layout& layout = editor_.layout();
    const int height = view.text_height;
    const int width = view.text_width;

    // Keep the cursor's row and column inside the window.
    const size_t cursor_row = layout.row_of(editor_.line());
    // Bring the bar and space above the text into view too; the cursor itself comes first.
    first_row_ = std::min(first_row_, layout.row_of(layout.first_shown_with(editor_.line())));
    if (cursor_row >= first_row_ + static_cast<size_t>(height)) first_row_ = cursor_row - static_cast<size_t>(height) + 1;
    const size_t cursor_col = editor_.column() - 1;
    if (cursor_col < first_column_) first_column_ = cursor_col;
    if (cursor_col >= first_column_ + static_cast<size_t>(width))
        first_column_ = cursor_col - static_cast<size_t>(width) + 1;

    const std::string help = !help_override_.empty() ? help_override_
                           : !message_.empty() ? message_
                           : settings.message_bar ? " Esc  Menus    F1  About    Ctrl+S  Save    Ctrl+F  Search" : "";
    // A hidden message bar covers another row while it has something to say, so that row must come back.
    const bool uncovered = !settings.message_bar && !drawn_help_.empty() && help != drawn_help_;
    const bool everything = !screen_valid_ || uncovered || drawn_lines_ != LINES || drawn_columns_ != COLS ||
        drawn_first_column_ != first_column_ || drawn_page_width_ != layout.widest_columns() || !(drawn_settings_ == settings);
    if (everything) {
        ui::fill(0, 0, LINES, COLS, ui::TEXT);
        drawn_rows_.assign(static_cast<size_t>(std::max(height, 0)), RowPicture());
        drawn_lines_ = LINES;
        drawn_columns_ = COLS;
        drawn_first_column_ = first_column_;
        drawn_page_width_ = layout.widest_columns();
        drawn_settings_ = settings;
        std::fill(std::begin(drawn_thumbs_), std::end(drawn_thumbs_), -1);
        if (settings.menu || menu_active_) menu_bar_.draw();
        if (settings.window_borders)
            // Slim edges remain independently switchable with the title strip.
            for (int row = view.window_top + 1; row <= view.window_bottom; ++row) {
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
    // A hidden message bar overlays the final row only while there is something to report.
    if (settings.message_bar || !help.empty()) {
        // It lies over the status bar or text when hidden, so then it always follows them.
        if (!settings.message_bar || everything || help != drawn_help_) {
            ui::fill(view.message_row, 0, 1, COLS, ui::MESSAGE);
            attrset(ui::attribute(ui::MESSAGE));
            ui::text(view.message_row, 0, help, COLS);
        }
    }
    drawn_help_ = help;
    attrset(A_NORMAL);
}

void Screen::show_key_first(int status, wint_t key) {
#if defined(__DJGPP__)
    // Elsewhere the whole job takes well under a thousandth of a second, so nothing is gained.
    const bool letter = status == OK && key > 32 && key < 127;
    const bool deletes = status == KEY_CODE_YES && key == KEY_BACKSPACE;
    if ((!letter && !deletes) || !screen_valid_ || editor_.has_selection()) return;
    const Layout& layout = editor_.layout();
    const size_t line_index = editor_.line(), row = layout.row_of(line_index);
    if (row < first_row_ || row - first_row_ >= drawn_rows_.size()) return;
    // Only plain lines, where a letter moves what follows it by exactly one place.
    const Line& line = layout.line(line_index);
    const auto& text = editor_.document()[line.paragraph];
    const size_t offset = editor_.cursor().offset;
    if (!line.columns.empty() || line.picture_row || line.break_rule || layout.has_fields(line.paragraph)) return;
    if (paragraph_layout_of(line.paragraph).alignment != ParagraphLayout::Left) return;
    if (deletes && (offset <= line.start || is_break(text[offset - 1]))) return;
    const auto view = geometry();
    const auto format = editor_.current_display_format();
    const size_t right_edge = first_column_ + static_cast<size_t>(view.text_width);
    const size_t column = line.origin + (offset - line.start); // of the cursor, in the document
    const size_t text_end = std::min(line.origin + line.length, right_edge);
    if (column < first_column_ + 1 || column >= right_edge) return;
    const auto place = [&](size_t document_column) { return view.text_left + static_cast<int>(document_column - first_column_); };
    const int screen_row = view.text_top + static_cast<int>(row - first_row_);
    constexpr size_t widest_screen = 256;
    chtype cells[widest_screen + 1];
    const int following = static_cast<int>(std::min(text_end > column ? text_end - column : 0, widest_screen));
    if (following) mvinchnstr(screen_row, place(column), cells, following);
    if (letter) {
        const wchar_t shown[] = {static_cast<wchar_t>(with_capitals(static_cast<char32_t>(key), format)), 0};
        attrset(screen_attributes(format));
        mvaddnwstr(screen_row, place(column), shown, 1);
        const int fits = std::min(following, static_cast<int>(right_edge - column) - 1);
        if (fits > 0) mvaddchnstr(screen_row, place(column) + 1, cells, fits);
        if (column + 1 < right_edge) move(screen_row, place(column) + 1);
    } else {
        if (following) mvaddchnstr(screen_row, place(column) - 1, cells, following);
        mvaddch(screen_row, place(column) - 1 + following, ' ' | ui::attribute(ui::TEXT));
        move(screen_row, place(column) - 1);
    }
    // This row no longer shows what was noted for it, so draw() must do it again.
    drawn_rows_[row - first_row_].kind = RowPicture::Unknown;
    refresh();
#else
    (void)status;
    (void)key;
#endif
}
}  // namespace ep
