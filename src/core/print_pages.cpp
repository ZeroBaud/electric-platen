// Turn the pages of Layout view into printed pages. Both use the same line and page breaks.
#include "core/print_pages.hpp"

#include <algorithm>

#include "core/character.hpp"
#include "core/formatting.hpp"
#include "core/utf8.hpp"
#include "core/worddoc.hpp"

namespace ep {
namespace {
constexpr char32_t kOptionalHyphen = 31; // Shown while editing; prints only where a word is divided.

// Whether a character is left out on paper. A note's number stays, or its note would belong to nothing,
// and so does the end of a section, which decides the page before it.
bool unprinted(const Document& document, size_t paragraph, size_t offset) {
    const char32_t character = document[paragraph][offset];
    if (character == kOptionalHyphen) return true;
    if (is_section_break(character)) return false;
    const auto& format = document.shown_char_format(paragraph, offset);
    return character_value(format, CharacterField::Hidden) && !(is_note_number(character) && is_field(format));
}

bool has_unprinted(const Document& document, size_t paragraph) {
    for (size_t offset = 0; offset < document[paragraph].size(); ++offset)
        if (unprinted(document, paragraph, offset)) return !picture_place(document, paragraph); // A picture's link is no text.
    return false;
}

// A copy without the characters that don't print; nothing if they all do.
std::optional<Document> without_unprinted(const Document& document) {
    std::optional<Document> result;
    for (size_t paragraph = document.size(); paragraph-- > 0;) { // Backwards: removing one moves those after it.
        if (!has_unprinted(document, paragraph)) continue;
        if (!result) result = document;
        const auto whole = document.paragraph_data(paragraph);
        auto kept = whole;
        kept.text.clear();
        kept.char_formats.clear();
        std::vector<size_t> new_offsets{0};
        for (size_t offset = 0; offset < whole.text.size(); ++offset) {
            if (!unprinted(document, paragraph, offset)) {
                kept.text.push_back(whole.text[offset]);
                kept.char_formats.push_back(document.char_format(paragraph, offset));
            }
            new_offsets.push_back(kept.text.size());
        }
        for (auto& anchor : kept.anchors) anchor.offset = new_offsets[std::min(anchor.offset, whole.text.size())];
        const bool gone = kept.text.empty() && kept.anchors.empty() && result->size() > 1 &&
            character_value(document.shown_mark_format(paragraph), CharacterField::Hidden);
        result->splice(paragraph, 1, gone ? std::vector<ParagraphData>{} : std::vector<ParagraphData>{kept});
    }
    return result;
}

PrintLook look_of(const FormatBytes& format) {
    const auto value = [&](CharacterField field) { return character_value(format, field); };
    PrintLook look;
    look.bold = value(CharacterField::Bold);
    look.italic = value(CharacterField::Italic);
    look.strike = value(CharacterField::Strike);
    look.small_capitals = value(CharacterField::SmallCapitals);
    look.underlines = value(CharacterField::DoubleUnderline) ? 2 : value(CharacterField::Underline) ? 1 : 0;
    look.baseline = static_cast<signed char>(value(CharacterField::Baseline));
    look.font = static_cast<unsigned char>(value(CharacterField::Font));
    look.half_points = static_cast<unsigned char>(value(CharacterField::Size));
    return look;
}

// The box-drawing characters of a border style.
struct Strokes { char32_t across, down, top_left, top_right, bottom_left, bottom_right, joins_below, joins_above; };
Strokes strokes_of(unsigned style) {
    switch (style) {
        case ParagraphLayout::DoubleLine: return {U'═', U'║', U'╔', U'╗', U'╚', U'╝', U'╤', U'╧'};
        case ParagraphLayout::SolidBlock: return {U'━', U'┃', U'┏', U'┓', U'┗', U'┛', U'┳', U'┻'};
        default: return {U'─', U'│', U'┌', U'┐', U'└', U'┘', U'┬', U'┴'};
    }
}

void add_run(PrintedPage& page, int column, int row, std::u32string text, const PrintLook& look = {}) {
    if (!text.empty()) page.runs.push_back({column * kPrintCell, row * kPrintRow, static_cast<int>(text.size()) * kPrintCell, kPrintCell, std::move(text), look});
}

// Letters placed exactly: one stroke of a border around its middle, or a rule stretched between two points.
void add_stroke(PrintedPage& page, int middle, int row, char32_t stroke, const PrintLook& look) {
    page.runs.push_back({middle - kPrintCell / 2, row * kPrintRow, kPrintCell, kPrintCell, std::u32string(1, stroke), look});
}
void add_rule(PrintedPage& page, int left, int right, int row, char32_t stroke, const PrintLook& look) {
    if (right <= left) return;
    const int count = std::max(1, (right - left + kPrintCell / 2) / kPrintCell);
    page.runs.push_back({left, row * kPrintRow, right - left, (right - left) / count, std::u32string(static_cast<size_t>(count), stroke), look});
}

// A picture prints as a box with its name until pictures themselves can be printed.
void add_picture_row(PrintedPage& page, const Line& line, const PicturePlace& picture, int left, int row) {
    const size_t width = line.picture_width;
    if (!width) return;
    const bool top = line.picture_row == 1, bottom = line.picture_row == line.picture_height;
    std::u32string box(width, top || bottom ? U'─' : U' ');
    box.front() = top ? U'┌' : bottom ? U'└' : U'│';
    if (width > 1) box.back() = top ? U'┐' : bottom ? U'┘' : U'│';
    if (!top && !bottom && width > 2) {
        std::u32string label;
        const size_t middle = line.picture_height / 2;
        if (line.picture_row == middle) label = picture.name;
        if (line.picture_row == middle + 1) label = picture.size;
        label.resize(std::min(label.size(), width - 2));
        box.replace((width - label.size()) / 2, label.size(), label);
    }
    add_run(page, left + static_cast<int>(line.origin), row, box);
}
}  // namespace

PrintPages::PrintPages(const Document& document, int default_tab_twips, const std::tm& clock, const PrinterDescription* printer,
                       const PageSetup& page) :
    original_(document), printer_(printer && printer->measured() ? std::optional(*printer) : std::nullopt), cleaned_(without_unprinted(document)) {
    PageSetup setup;
    setup.layout_width = 1;
    setup.columns = page.columns;
    setup.printer = printer_ ? &*printer_ : nullptr;
    const auto& text = this->document();
    layout_.build(text, setup, clock, default_tab_twips);
    // A page number that grows a digit can move what follows, so look again until nothing changes.
    // Each look corrects one line; the limit only guards against a document that never settles.
    const size_t enough = layout_.line_count() * 2 + 10;
    for (size_t look = 0; look < enough && !view_.adjust_fields(text, layout_, layout_.line_count() + 1); ++look) {}
    while (!view_.settle_some(text, layout_)) {}
    size_t top = 0;
    while (true) {
        const auto& page = view_.at_row(top, text, layout_);
        tops_.push_back(top);
        if (page.next >= layout_.line_count()) break;
        top = page.top + static_cast<size_t>(page.height + 4);
    }
}

const SectionGeometry& PrintPages::section_of(const ViewPage& page) const {
    return layout_.section_for(layout_.line(std::min(page.first, layout_.line_count() - 1)).paragraph);
}

PrintPages::Paper PrintPages::paper(size_t index) {
    const auto& section = section_of(view_.at_row(tops_.at(index), document(), layout_));
    return {(section.paper_twips + kPrintCell / 2) / kPrintCell * kPrintCell, section.paper_height * kPrintRow};
}

int PrintPages::usual_letter() const {
    if (!measured()) return kPrintCell;
    const auto& text = document();
    size_t total = 0, count = 0;
    for (size_t paragraph = 0; paragraph < text.size(); ++paragraph)
        for (size_t offset = 0; offset < text[paragraph].size(); ++offset) {
            const char32_t character = text[paragraph][offset];
            if (character < U' ' || is_break(character)) continue;
            total += layout_.letter_width(text, paragraph, offset, character);
            ++count;
        }
    return count ? static_cast<int>(total / count) : kPrintCell;
}

PrintedPage PrintPages::page(size_t index) {
    const auto& text = document();
    const auto& page = view_.at_row(tops_.at(index), text, layout_);
    const auto& section = section_of(page);
    const int left_margin = units(section.left_twips);
    PrintedPage printed;
    printed.width = paper(index).width;
    printed.height = paper(index).height;
    // Pages without running text show only one row of their top margin in Layout view.
    const int hidden_margin = page.body_top == 1 ? section.top_margin - 1 : 0;
    constexpr int text_cell = 2; // Where Layout's sheet begins its text.
    const auto add = [&](const PageLine& place, bool from_edge) {
        const int row = static_cast<int>(place.row - page.top) + hidden_margin;
        if (row >= 0) add_line(printed, place, from_edge ? 0 : place.left - text_cell + left_margin, row);
    };
    for (const auto& place : page.lines)
        if (!place.text(layout_).running) add(place, false);
    for (const auto& place : page.running)
        add(place, header_value(text.shown_para_format(layout_.line(place.line).paragraph), HeaderField::FromEdge));
    if (page.numbering.place) add_number(printed, page, section);
    return printed;
}

void PrintPages::add_number(PrintedPage& printed, const ViewPage& page, const SectionGeometry& section) const {
    PrintRun number;
    if (measured()) {
        number.text = from_utf8(page_number_text(page.number, page.numbering.style));
        for (const char32_t letter : number.text) number.width += printer_->letter_width(0, false, false, number.look.half_points, letter);
        const int room = section.text_twips - number.width;
        const int inside = page.numbering.alignment == 1 ? room : page.numbering.alignment == 2 ? room / 2 : page.numbering.alignment == 3 ? 0 : page.numbering.left;
        number.left = section.left_twips + std::max(0, std::min(inside, room));
    } else {
        constexpr int text_cell = 2; // Where Layout's sheet begins its text.
        const auto mark = page_number_mark(page, section.width * section.count + section.gap * (section.count - 1));
        number.text = from_utf8(mark.text);
        number.advance = kPrintCell;
        number.width = static_cast<int>(number.text.size()) * kPrintCell;
        number.left = (mark.column - text_cell + units(section.left_twips)) * kPrintCell;
    }
    if (number.text.empty()) return;
    int row = std::clamp((page.numbering.top + kPrintRow / 2) / kPrintRow, 0, std::max(0, section.paper_height - 1));
    // Rounded to whole lines, the number can land on a header or footer a half line away: it then moves
    // to the next line towards the paper's edge.
    const auto taken = [&] {
        return std::any_of(printed.runs.begin(), printed.runs.end(), [&](const PrintRun& run) {
            return run.top == row * kPrintRow && run.left < number.left + number.width && run.left + run.width > number.left;
        });
    };
    const int step = page.numbering.place == 2 ? 1 : -1;
    const int wanted = row;
    while (taken() && row + step >= 0 && row + step < section.paper_height) row += step;
    if (taken()) row = wanted;
    number.top = row * kPrintRow;
    printed.runs.push_back(std::move(number));
}

// The picture's box, with real widths: its strokes stand exactly on the picture's edges.
void PrintPages::add_picture(PrintedPage& page, const Line& line, const PicturePlace& picture, int left, int row) const {
    if (!measured()) { add_picture_row(page, line, picture, left, row); return; }
    const int from = left + static_cast<int>(line.origin) + kPrintCell / 2, to = from + static_cast<int>(line.picture_width) - kPrintCell;
    const bool top = line.picture_row == 1, bottom = line.picture_row == line.picture_height;
    if (top || bottom) add_rule(page, from, to, row, U'─', {});
    add_stroke(page, from, row, top ? U'┌' : bottom ? U'└' : U'│', {});
    add_stroke(page, to, row, top ? U'┐' : bottom ? U'┘' : U'│', {});
    const size_t middle = line.picture_height / 2;
    if (top || bottom || (line.picture_row != middle && line.picture_row != middle + 1)) return;
    PrintRun label;
    label.top = row * kPrintRow;
    for (const char32_t letter : line.picture_row == middle ? picture.name : picture.size) {
        const int width = printer_->letter_width(0, false, false, label.look.half_points, letter);
        if (label.width + width > to - from - kPrintCell) break;
        label.width += width;
        label.text.push_back(letter);
    }
    label.left = from + (to - from - label.width) / 2;
    if (!label.text.empty()) page.runs.push_back(std::move(label));
}

// A row of a paragraph's border above or below it.
void PrintPages::add_border(PrintedPage& page, const Line& line, const ParagraphLayout& paragraph, int left, int border_left, int border_right, int row) const {
    const auto strokes = strokes_of(paragraph.border_style);
    const bool left_side = paragraph.border_sides & ParagraphLayout::BorderLeft, right_side = paragraph.border_sides & ParagraphLayout::BorderRight;
    PrintLook look;
    look.bold = paragraph.border_style == ParagraphLayout::BoldLine;
    const bool above = line.border_rule == ParagraphLayout::BorderAbove;
    // The lines of a table's columns join the frame around it.
    const char32_t join = above ? strokes.joins_below : strokes.joins_above;
    if (measured()) {
        const int from = left + border_left - left_side * kPrintCell / 2, to = left + border_right + right_side * kPrintCell / 2;
        add_rule(page, from, to, row, strokes.across, look);
        for (const auto& stop : paragraph.tabs)
            if (stop.kind == ParagraphLayout::BarTab && stop.position > border_left && stop.position < border_right)
                add_stroke(page, left + stop.position, row, join, look);
        if (left_side) add_stroke(page, from, row, above ? strokes.top_left : strokes.bottom_left, look);
        if (right_side) add_stroke(page, to, row, above ? strokes.top_right : strokes.bottom_right, look);
        return;
    }
    std::u32string rule(static_cast<size_t>(border_right - border_left), strokes.across);
    for (const auto& stop : paragraph.tabs)
        if (const int bar = units(stop.position) - border_left;
            stop.kind == ParagraphLayout::BarTab && bar >= 0 && bar < static_cast<int>(rule.size())) rule[static_cast<size_t>(bar)] = join;
    if (left_side) rule.insert(rule.begin(), above ? strokes.top_left : strokes.bottom_left);
    if (right_side) rule.push_back(above ? strokes.top_right : strokes.bottom_right);
    add_run(page, left + border_left - left_side, row, rule, look);
}

// A line's text with real widths: one run for each word, so that small roundings never add up.
void PrintPages::add_words(PrintedPage& page, const PageLine& place, const ParagraphLayout& paragraph, int left, int row, size_t length) const {
    const auto& text = document();
    const Line& line = place.text(layout_);
    const auto& stored = text[line.paragraph];
    PrintRun word;
    const auto flush = [&] {
        if (!word.text.empty()) page.runs.push_back(word);
        word = {};
    };
    const auto add = [&](int from, int width, char32_t letter, const PrintLook& look) {
        if (!word.text.empty() && !(look == word.look)) flush();
        if (word.text.empty()) { word.left = from; word.top = row * kPrintRow; word.look = look; }
        word.text.push_back(letter);
        word.width = from + width - word.left;
    };
    for (size_t index = 0; index < length; ++index) {
        const size_t offset = line.start + index;
        const char32_t character = stored[offset];
        const int from = left + static_cast<int>(line.columns[index]), to = left + static_cast<int>(line.columns[index + 1]);
        const auto& format = text.shown_char_format(line.paragraph, offset);
        const auto look = look_of(format);
        if (is_field(format) && is_shown_field(character)) {
            int at = from;
            for (const char32_t letter : layout_.field_text(character, layout_.field_value(text, {line.paragraph, offset}, place.page))) {
                const int width = static_cast<int>(layout_.letter_width(text, line.paragraph, offset, letter));
                add(at, width, letter, look);
                at += width;
            }
            continue;
        }
        if (character == U' ' || character == U'\t') {
            flush();
            char32_t leader = U' ';
            if (character == U'\t')
                for (const auto& stop : paragraph.tabs) {
                    if (stop.kind == ParagraphLayout::BarTab || stop.position <= from - left) continue;
                    static const std::u32string leaders = U" .-_";
                    if (stop.position >= to - left && stop.leader < leaders.size()) leader = leaders[stop.leader];
                    break;
                }
            if (leader != U' ') { // As many as fit, ending at the stop so that they line up.
                const int width = static_cast<int>(layout_.letter_width(text, line.paragraph, offset, leader));
                const int count = (to - from) / width;
                if (count) page.runs.push_back({to - count * width, row * kPrintRow, count * width, 0, std::u32string(static_cast<size_t>(count), leader), look});
            } else if (look.underlines || look.strike) page.runs.push_back({from, row * kPrintRow, to - from, 0, U" ", look}); // Only its line shows.
            continue;
        }
        if (character < U' ' || character == 127) continue; // Line ends and other marks leave no ink.
        auto letter_look = look;
        char32_t letter = character;
        if ((look.small_capitals || character_value(format, CharacterField::Capitals)) && letter >= U'a' && letter <= U'z') {
            letter -= U'a' - U'A';
            if (look.small_capitals) letter_look.half_points = static_cast<unsigned char>(small_capital_size(look.half_points));
        }
        add(from, to - from, letter, letter_look);
    }
    flush();
}

void PrintPages::add_line(PrintedPage& page, const PageLine& place, int left, int row) const {
    const auto& text = document();
    const Line& line = place.text(layout_);
    if (line.break_rule) return;
    const auto& stored = text[line.paragraph];
    if (line.length && is_break(stored[line.start])) return;
    if (line.footnotes) { // The line between the text and its notes; two inches is our own choice.
        add_rule(page, left * layout_.unit(), left * layout_.unit() + 20 * kPrintCell, row, U'─', {});
        return;
    }
    const auto paragraph = paragraph_layout(text.shown_para_format(line.paragraph));
    const int border_left = std::clamp(units(paragraph.left), 0, std::max(0, place.width - 1));
    const int border_right = std::max(border_left + 1, place.width - units(paragraph.right));
    const bool left_side = !line.outside && (paragraph.border_sides & ParagraphLayout::BorderLeft);
    const bool right_side = !line.outside && (paragraph.border_sides & ParagraphLayout::BorderRight);
    if (paragraph.shading && !line.outside) {
        // Up to the border lines, which run through the middle of their cells, and not beyond them.
        const int first = (left + border_left) * layout_.unit() - left_side * kPrintCell / 2;
        const int last = (left + border_right) * layout_.unit() + right_side * kPrintCell / 2;
        const int above = line.border_rule == ParagraphLayout::BorderAbove ? kPrintRow / 2 : 0;
        const int height = line.border_rule ? kPrintRow / 2 : kPrintRow;
        page.shades.push_back({first, row * kPrintRow + above, last - first, height, paragraph.shading});
    }
    const auto strokes = strokes_of(paragraph.border_style);
    PrintLook border;
    border.bold = paragraph.border_style == ParagraphLayout::BoldLine;
    if (line.border_rule) {
        add_border(page, line, paragraph, left, border_left, border_right, row);
        return;
    }
    if (left_side) add_stroke(page, (left + border_left) * layout_.unit() - kPrintCell / 2, row, strokes.down, border);
    if (right_side) add_stroke(page, (left + border_right) * layout_.unit() + kPrintCell / 2, row, strokes.down, border);
    if (line.picture_row) {
        if (const auto picture = picture_place(text, line.paragraph)) {
            add_picture(page, line, *picture, left, row);
            page.pictures.push_back({(left + static_cast<int>(line.origin)) * layout_.unit(), row * kPrintRow,
                static_cast<int>(line.picture_width) * layout_.unit(), static_cast<int>(line.picture_row) - 1,
                static_cast<int>(line.picture_height), to_utf8(picture->name)});
        }
        return;
    }
    if (line.blank) return;

    // Spaces that a line was wrapped at hang past the edge and leave no ink.
    size_t length = line.length;
    while (length && stored[line.start + length - 1] == U' ') --length;
    if (measured()) {
        add_words(page, place, paragraph, left, row, length);
        for (const auto& stop : paragraph.tabs)
            if (stop.kind == ParagraphLayout::BarTab && stop.position < place.width) add_stroke(page, left + stop.position, row, U'│', {});
        return;
    }
    std::u32string run;
    size_t run_column = 0;
    PrintLook run_look, look;
    uint32_t known_format = 0;
    bool have_format = false, field = false, capitals = false;
    const auto flush = [&] {
        add_run(page, left + static_cast<int>(run_column), row, run, run_look);
        run.clear();
    };
    const auto add_cell = [&](size_t column, char32_t character) {
        if (!run.empty() && (!(look == run_look) || column != run_column + run.size())) flush();
        if (run.empty()) { run_column = column; run_look = look; }
        run.push_back(character);
    };
    for (size_t index = 0; index < length; ++index) {
        const size_t offset = line.start + index;
        const size_t column = line.columns.empty() ? line.origin + index : line.columns[index];
        const size_t next = line.columns.empty() ? column + 1 : line.columns[index + 1];
        const char32_t character = stored[offset];
        const uint32_t format_id = text.char_format_id(line.paragraph, offset);
        if (!have_format || format_id != known_format) {
            const auto& format = text.shown_char_format(line.paragraph, offset);
            look = look_of(format);
            field = is_field(format);
            capitals = look.small_capitals || character_value(format, CharacterField::Capitals);
            known_format = format_id;
            have_format = true;
        }
        if (field && is_shown_field(character)) {
            const auto shown = layout_.field_text(character, layout_.field_value(text, {line.paragraph, offset}, place.page));
            for (size_t cell = column; cell < next; ++cell) add_cell(cell, cell - column < shown.size() ? shown[cell - column] : U' ');
            continue;
        }
        char32_t shown = character < U' ' || character == 127 ? U' ' : character; // Tabs, line ends and other marks leave no ink.
        if (capitals && shown >= U'a' && shown <= U'z') shown -= U'a' - U'A';
        char32_t gap = U' ';
        if (character == U'\t')
            for (const auto& stop : paragraph.tabs) {
                const size_t stop_column = static_cast<size_t>(std::max(0, units(stop.position)));
                if (stop.kind == ParagraphLayout::BarTab || stop_column <= column) continue;
                static const std::u32string leaders = U" .-_";
                if (stop_column >= next && stop.leader < leaders.size()) gap = leaders[stop.leader];
                break;
            }
        for (size_t cell = column; cell < next; ++cell) add_cell(cell, cell == column && character != U'\t' ? shown : gap);
    }
    flush();
    // Last, because the gap a tab leaves would cover them. Outputs that print spaces must keep this order.
    for (const auto& stop : paragraph.tabs)
        if (stop.kind == ParagraphLayout::BarTab && units(stop.position) < place.width)
            add_run(page, left + units(stop.position), row, U"│");
}

}  // namespace ep
