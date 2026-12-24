#include "core/page_view.hpp"
#include <algorithm>
#include <cstdlib>
#include "core/utf8.hpp"
#include <limits>
#include <tuple>
#include "core/character.hpp"
#include "core/formatting.hpp"
#include "core/picture_file.hpp"
#include "core/worddoc.hpp"

namespace ep {

// Parse bounded decimal inches explicitly: malformed or overflowing numbers stay text.
std::optional<PicturePlace> picture_place(const Document& document, size_t paragraph) {
    const auto& text = document[paragraph];
    if (text.substr(0, 3) != U".G.") return {};
    const size_t newline = text.find(U'\v');
    const size_t end = newline == std::u32string::npos ? text.size() : newline;
    // NEWS marks the three-character .G. introducer hidden, rather than the whole link.
    constexpr size_t picture_prefix_length = 3;
    for (size_t offset = 0; offset < picture_prefix_length; ++offset)
        if (!character_value(document.char_format(paragraph, offset), CharacterField::Hidden)) return {};
    std::vector<std::u32string> parts;
    size_t start = 3;
    for (size_t offset = start; offset <= end; ++offset) {
        if (offset == end || text[offset] == U';') {
            parts.push_back(text.substr(start, offset - start));
            start = offset + 1;
        }
    }
    if (parts.size() != 4 || parts[0].empty() ||
        std::find(picture_kinds().begin(), picture_kinds().end(), to_utf8(parts[3])) == picture_kinds().end()) return {};
    // Measurements are decimal inches terminated by a literal inch mark. They are
    // kept as whole thousandths, finer than Word's own 1440ths; later digits are dropped.
    const auto thousandths = [](const std::u32string& value) -> int {
        if (value.size() < 2 || value.back() != U'"') return 0;
        constexpr int maximum_picture_inches = 1000; // Larger links stay text rather than allocating unbounded screen rows.
        int inches = 0, fraction = 0, place = 1000;
        bool digit_seen = false, point_seen = false;
        for (size_t offset = 0; offset + 1 < value.size(); ++offset) {
            const char32_t character = value[offset];
            if (character == U'.' && !point_seen) {
                point_seen = true;
                continue;
            }
            if (character < U'0' || character > U'9') return 0;
            digit_seen = true;
            const int digit = static_cast<int>(character - U'0');
            if (point_seen) {
                place /= 10;
                fraction += digit * place;
            }
            else inches = inches * 10 + digit;
            if (inches > maximum_picture_inches) return 0;
        }
        return digit_seen ? inches * 1000 + fraction : 0;
    };
    PicturePlace result;
    result.width = thousandths(parts[1]);
    result.height = thousandths(parts[2]);
    if (result.width <= 0 || result.height <= 0) return {};
    result.name = parts[0];
    result.size = parts[1] + U" × " + parts[2];
    result.end = newline == std::u32string::npos ? end : end + 1;
    return result;
}

// MS 1989 special characters 1, 2 and 3 mean page, current date and current time.
std::u32string Layout::field_text(char32_t character, size_t value) const {
    constexpr char32_t page_field = 1, date_field = 2, time_field = 3;
    if (character == page_field || is_note_number(character)) return from_utf8(std::to_string(value));
    static const char* months[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
    if (character == date_field) return from_utf8(std::string(months[std::clamp(clock_.tm_mon, 0, 11)]) + " " +
        std::to_string(clock_.tm_mday) + ", " + std::to_string(clock_.tm_year + 1900));
    if (character == time_field) return from_utf8(std::to_string(clock_.tm_hour % 12 ? clock_.tm_hour % 12 : 12) + ":" +
        (clock_.tm_min < 10 ? "0" : "") + std::to_string(clock_.tm_min) + (clock_.tm_hour < 12 ? " AM" : " PM"));
    return U"•";
}

// Keep the named box and its caption together without loading image contents.
std::vector<Line> Layout::picture_lines(const Document& doc, size_t paragraph_index,
                                       const PicturePlace& picture, int left, int right) const {
    const int page_width = paragraph_columns_[paragraph_index];
    // The caption uses the same wrapping engine but begins below the box.
    auto paragraph_lines = wrap(doc[paragraph_index].substr(picture.end), paragraph_index,
        static_cast<size_t>(page_width - left - right));
    for (auto& line : paragraph_lines) line.start += picture.end;
    // Ten cells and six lines per inch; a picture wider than its column shrinks in proportion.
    constexpr int cells_per_inch = 10, lines_per_inch = 6, per_inch = 1000;
    const int available = page_width - left - right;
    const bool shrink = picture.width * cells_per_inch > available * per_inch;
    const int wanted_width = shrink ? available : (picture.width * cells_per_inch + per_inch / 2) / per_inch;
    // Heights go up to a million thousandths, so shrinking needs the longer type.
    const long long divisor = shrink ? static_cast<long long>(picture.width) * cells_per_inch : per_inch;
    const long long height = static_cast<long long>(picture.height) * lines_per_inch * (shrink ? available : 1);
    const size_t minimum_width = std::max(picture.name.size() + 4, std::max(picture.size.size() + 2, size_t(16)));
    const size_t box_width = std::min(static_cast<size_t>(available),
        std::max(minimum_width, static_cast<size_t>(wanted_width)));
    const size_t box_height = std::max<size_t>(5, static_cast<size_t>((height + divisor / 2) / divisor));
    // The box stands where its paragraph's alignment puts it; 1 is centered and 2 is right.
    const int alignment = paragraph_value(doc.para_format(paragraph_index), ParagraphField::Alignment);
    const size_t slack = static_cast<size_t>(available) - box_width;
    const size_t box_left = static_cast<size_t>(left) + (alignment == 1 ? slack / 2 : alignment == 2 ? slack : 0);
    std::vector<Line> box;
    for (size_t row = 0; row < box_height; ++row) {
        Line line{paragraph_index, 0, row ? 0 : picture.end, false};
        line.picture_row = row + 1;
        line.picture_height = box_height;
        line.picture_width = box_width;
        line.origin = box_left;
        line.blank = row != 0;
        if (!row) {
            line.columns.assign(picture.end + 1, box_left);
            line.columns.back() += box_width;
        }
        box.push_back(std::move(line));
    }
    box.insert(box.end(), paragraph_lines.begin(), paragraph_lines.end());
    return box;
}

// Decode section dimensions once when wrapping is rebuilt, keeping Draft's cache small.
void Layout::measure_sections(const Document& document, const PageSetup& page,
                             GapList<int>& widths, GapList<int>& heights) {
    int width = std::max(page.columns, 1), height = std::max(page.body_lines(), 1);
    SectionGeometry geometry;
    geometry.height = height;
    // Recalculate dimensions only at section boundaries, preserving Draft's build cost.
    const auto measure = [&](const SectionProperties& properties) {
        width = std::max(1, (properties.column_width + 72) / 144);
        height = std::max(1, (properties.text_height + 120) / 240);
        geometry = SectionGeometry{};
        geometry.count = std::clamp(static_cast<int>(properties.columns), 1, 16);
        geometry.gap = (properties.column_spacing + 72) / 144;
        geometry.height = std::clamp(height, 1, 600);
        geometry.start = properties.break_kind;
        geometry.width = width;
        geometry.top_margin = (properties.top_margin + 120) / 240;
        geometry.paper_height = (properties.page_height + 120) / 240;
        geometry.left_margin = (properties.left_margin + 72) / 144;
        geometry.header_row = (properties.header_top + 120) / 240;
        geometry.footer_row = (properties.footer_top + 120) / 240;
        if (!page.layout_width) return;
        const int text_width = geometry.count * properties.column_width + (geometry.count - 1) * properties.column_spacing;
        geometry.numbers = {static_cast<unsigned char>(page_number_value(properties, PageNumberField::Place)),
                            static_cast<unsigned char>(properties.page_number_alignment),
                            static_cast<unsigned char>(properties.page_number_format), properties.first_page_number,
                            properties.page_number_left - properties.left_margin, std::max(1, text_width)};
        // Rounded up, two columns can be a character wider than the page; the last letters would be cut.
        const int page_cells = (text_width + 72) / 144;
        if (width * geometry.count + geometry.gap * (geometry.count - 1) > page_cells)
            width = std::max(1, (page_cells - geometry.gap * (geometry.count - 1)) / geometry.count);
        const int whole = width * geometry.count + geometry.gap * (geometry.count - 1);
        // The page grows with the window. Text between 1 inch margins fills it, and wider margins
        // leave it narrower in proportion, so that changing them shows in a wide window too.
        constexpr int usual_margins = 2 * 1440;
        const int usual = std::max(whole, (properties.page_width - usual_margins) / 144);
        const int available = page.layout_width * whole / std::max(usual, 1);
        if (available > whole)
            width = std::max(1, (available - geometry.gap * (geometry.count - 1)) / geometry.count);
        geometry.width = width;
    };
    if (document.has_section_table || document.has_final_section) measure(document.final_section);
    else if (page.layout_width > width) width = page.layout_width;
    geometry.width = width;
    section_starts_.assign(document.size(), 0);
    widths.assign(document.size(), 0);
    heights.assign(document.size(), 0);
    if (page.layout_width) {
        sections_.assign(std::vector<SectionGeometry>(document.size()));
        view_field_pages_.assign(std::vector<std::vector<size_t>>(document.size()));
    }
    size_t section_identity = 0;
    // Section properties belong to their ending marker (Word SEP, MS 1989 pp. 27–29).
    for (size_t paragraph = document.size(); paragraph-- > 0;) {
        if (document.section_breaks(paragraph)) {
            measure(document.section_format(*std::find_if(document[paragraph].begin(), document[paragraph].end(), is_section_break)));
            ++section_identity;
        }
        geometry.identity = section_identity;
        section_starts_[paragraph] = static_cast<unsigned char>(geometry.start);
        const auto& format = document.para_format(paragraph);
        const bool running = format.size() > 16 && (static_cast<unsigned char>(format[16]) & 15);
        widths[paragraph] = running && page.layout_width ? width * geometry.count + geometry.gap * (geometry.count - 1) : width;
        heights[paragraph] = height;
        if (page.layout_width) sections_[paragraph] = geometry;
    }
}

// Changing a field's digit count only rewraps its own paragraph, never the document tail.
bool Layout::hint_page_fields(const Document& document, size_t index, size_t page) {
    const auto& current = line(index);
    const size_t paragraph = current.paragraph;
    if (!(paragraph_fields_[paragraph] & PageField) || view_field_pages_.empty()) return false;
    bool changed = false;
    const auto digits = [](size_t number) {
        size_t count = 1;
        while (number >= 10) { number /= 10; ++count; }
        return count;
    };
    for (size_t offset = current.start; offset < current.start + current.length; ++offset) {
        if (document[paragraph][offset] != 1 || !is_field(document.char_format(paragraph, offset))) continue;
        auto& previous = view_field_pages_[paragraph][offset];
        changed = changed || digits(previous) != digits(page);
        previous = page;
    }
    if (!changed) return false;
    const size_t first = first_line_of(paragraph), after = first_line_of(paragraph + 1);
    settle(after);
    std::vector<Line> rebuilt;
    append_paragraph(document, paragraph, rebuilt);
    const size_t end = first + rebuilt.size();
    lines_.replace(first, after - first, std::move(rebuilt));
    renumbered_ = renumbered_ - after + end;
    changed_until_ = changed_until_ > after ? changed_until_ - after + end : end;
    changed_from_ = keep_restart(first);
    numbered_ = changed_from_;
    ++revision_;
    return true;
}

// An edit can rebalance its whole page, so invalidate from that page's beginning.
void PageView::sync(const Layout& layout) {
    if (revision_ == layout.revision()) return;
    const size_t changed = layout.revision() == revision_ + 1 ? layout.changed_from() : 0;
    field_checked_ = std::min(field_checked_, changed);
    const auto end = pages_.begin() + static_cast<std::ptrdiff_t>(valid_);
    const auto affected = std::upper_bound(pages_.begin(), end, changed,
        [](size_t line, const ViewPage& page) { return line < page.next; });
    valid_ = static_cast<size_t>(affected - pages_.begin());
    // A section beginning just after a full page may rebalance the preceding one.
    if (valid_ && pages_[valid_ - 1].next == changed) --valid_;
    revision_ = layout.revision();
}

// The number keeps its place in proportion when the sheet is drawn wider than the paper.
PageNumberMark page_number_mark(const ViewPage& page, int width) {
    PageNumberMark mark;
    mark.row = page.numbering.place == 2 ? page.top + static_cast<size_t>(page.height + 1) : page.top;
    if (!page.numbering.place) return mark;
    mark.text = page_number_text(page.number, page.numbering.style);
    const int length = static_cast<int>(mark.text.size());
    constexpr int margin = 2; // Cells between the sheet's edge and its text.
    switch (page.numbering.alignment) {
        case 3: mark.column = margin; break;
        case 2: mark.column = margin + (width - length) / 2; break;
        case 1: mark.column = margin + width - length; break;
        default: mark.column = margin + static_cast<int>(static_cast<long long>(page.numbering.left) * width / page.numbering.text_width);
    }
    mark.column = std::max(margin, std::min(mark.column, margin + width - length));
    return mark;
}

// Completion is checked without asking Layout to number all its Draft pages.
bool PageView::settled(const Layout& layout) const {
    return valid_ && pages_[valid_ - 1].next >= layout.line_count();
}

// Read only the next page's worth of lines; continuous sections are balanced locally.
ViewPage PageView::compose(const Document& document, const Layout& layout) const {
    ViewPage page;
    page.first = page.next = valid_ ? pages_[valid_ - 1].next : 0;
    page.top = valid_ ? pages_[valid_ - 1].top + static_cast<size_t>(pages_[valid_ - 1].height + 4) : 0;
    if (page.first >= layout.line_count()) return page;
    const auto& section = layout.section_for(layout.line(page.first).paragraph);
    page.height = section.height;
    page.numbering = section.numbers;
    page.number = valid_ ? pages_[valid_ - 1].number + 1 : 1;
    // Only a section that starts with this page can restart its number. An empty sheet follows a section too.
    bool starts_section = !valid_ || pages_[valid_ - 1].lines.empty();
    if (!starts_section) {
        const auto& previous = layout.line(pages_[valid_ - 1].lines.back().line);
        starts_section = previous.length && is_section_break(document[previous.paragraph][previous.start]);
    }
    const size_t continued = page.number;
    if (starts_section && page.numbering.start != 65535) page.number = page.numbering.start;
    // MS 1989 p. 29: odd/even starts insert an empty intervening sheet.
    if (valid_ && !pages_[valid_ - 1].lines.empty()) {
        const auto& previous = layout.line(pages_[valid_ - 1].lines.back().line);
        const auto& text = document[previous.paragraph];
        const unsigned start = layout.section_for(layout.line(page.first).paragraph).start;
        const size_t number = valid_ + 1;
        if (previous.length && is_section_break(text[previous.start]) &&
            ((start == 3 && number % 2 == 0) || (start == 4 && number % 2 != 0))) {
            page.number = continued;
            page.numbering = {}; // Nothing is printed on the empty sheet.
            return page;
        }
    }
    // Running text uses actual rounded paper margins; plain pages retain their compact view.
    const bool running = std::any_of(layout.running_paragraphs().begin(), layout.running_paragraphs().end(),
        [&](size_t paragraph) { return layout.section_for(paragraph).identity == section.identity; });
    page.body_top = running ? std::max(1, section.top_margin) : 1;
    if (running) page.height = std::max(section.paper_height, section.height + page.body_top);
    page.body_height = section.height;
    add_running(page, document, layout, starts_section);
    int section_top = 0;
    int first_column = 0;
    while (page.next < layout.line_count() && section_top < page.body_height) {
        const auto geometry = layout.section_for(layout.line(page.next).paragraph);
        const int width = geometry.width;
        if (first_column >= geometry.count) break;
        if (section_top >= geometry.height) break;
        const int room = std::max(1, std::min(page.body_height, geometry.height) - section_top);
        const size_t begin = page.next;
        const size_t capacity = static_cast<size_t>(room * (geometry.count - first_column));
        unsigned break_kind = 0;
        bool section_end = false, page_end = false;
        size_t consumed = 0, occupied = 0;
        bool forced_column = false;
        bool kept = false; // Keep groups use full-height columns instead of rebalancing them.
        while (page.next < layout.line_count()) {
            const auto& line = layout.line(page.next);
            const auto& text = document[line.paragraph];
            const bool rule = line.length && is_break(text[line.start]);
            if (line.running && !rule) { ++page.next; continue; }
            // A hard break after a full column still belongs to the page it ends.
            if (occupied >= capacity && !rule) break;
            if (!rule) {
                const size_t required = line.keep ? layout.keep_requirement(page.next, static_cast<size_t>(room)) : 1;
                kept = kept || required > 1;
                const size_t remaining = static_cast<size_t>(room) - occupied % static_cast<size_t>(room);
                if (required > remaining) occupied += remaining;
                if (occupied >= capacity) break;
            }
            ++page.next;
            ++consumed;
            if (rule) {
                section_end = is_section_break(text[line.start]);
                page_end = !section_end;
                if (section_end && page.next < layout.line_count())
                    break_kind = layout.section_for(layout.line(page.next).paragraph).start;
                break;
            }
            ++occupied;
            if (line.length && text[line.start + line.length - 1] == 14) {
                forced_column = true;
                occupied += (static_cast<size_t>(room) - occupied % static_cast<size_t>(room)) % static_cast<size_t>(room);
            }
        }
        const bool complete = section_end || page.next == layout.line_count();
        const int columns_left = geometry.count - first_column;
        const int balanced = complete && !page_end && !forced_column && !kept && break_kind == 0 ?
            std::clamp(static_cast<int>((consumed + static_cast<size_t>(columns_left) - 1) / static_cast<size_t>(columns_left)), 1, room) : room;
        arrange(page, begin, section_top, first_column, balanced, geometry, document, layout);
        const int column = page.lines.empty() ? first_column :
            (page.lines.back().left - 2) / (width + geometry.gap);
        if (page_end || !complete || occupied >= capacity) break;
        if (section_end && break_kind >= 2) break;
        if (section_end && break_kind == 1) {
            first_column = column + 1;
            if (first_column >= geometry.count) break;
        } else {
            section_top += balanced;
            first_column = 0;
        }
    }
    map_running_sources(page, layout);
    return page;
}

// A leading linked figure occupies the foot of the last column, as in the approved drawing.
// This is a display convention: no missing Word positioning property is invented or saved.
void PageView::arrange(ViewPage& page, size_t begin, int top, int first_column, int height,
                       const SectionGeometry& geometry, const Document& document, const Layout& layout) const {
    const auto& first = layout.line(begin);
    const int width = geometry.width;
    size_t figure_end = begin;
    if (!first.running && geometry.count > 1 && first_column == 0 && picture_place(document, first.paragraph)) {
        while (figure_end < page.next && layout.line(figure_end).paragraph == first.paragraph) ++figure_end;
        // Keep figures taller than a column in the ordinary flow, including continuation pages.
        if (figure_end - begin >= static_cast<size_t>(height) || first.start != 0) figure_end = begin;
    }
    const int reserved = static_cast<int>(figure_end - begin);
    int column = first_column, row = 0;
    for (size_t index = begin; index < page.next; ++index) {
        int placed_column = column, placed_row = row;
        if (layout.line(index).running && !layout.line(index).break_rule) {
            page.lines.push_back({index, page.top, 2, width, valid_ + 1, top});
            continue;
        }
        if (index < figure_end) {
            placed_column = geometry.count - 1;
            placed_row = height - reserved + static_cast<int>(index - begin);
        } else {
            const int limit = height - (column == geometry.count - 1 ? reserved : 0);
            const auto& line = layout.line(index);
            const auto& text = document[line.paragraph];
            const bool rule = line.length && is_break(text[line.start]);
            if (!rule && line.keep && row > 0 && layout.keep_requirement(index, static_cast<size_t>(limit)) > static_cast<size_t>(std::max(0, limit - row))) {
                ++column;
                row = 0;
            }
            if (row >= limit && (!rule || column + 1 < geometry.count)) { ++column; row = 0; }
            placed_column = column;
            placed_row = row++;
            // MS 1989 p. 11: character 14 starts the next snaking column.
            if (line.length && text[line.start + line.length - 1] == 14) row = height;
        }
        page.lines.push_back({index, page.top + static_cast<size_t>(page.body_top + top + placed_row),
                              2 + placed_column * (width + geometry.gap), width, valid_ + 1, top});
    }
}

// Reuse a stale slot rather than freeing every later page when somebody types.
bool PageView::settle_some(const Document& document, const Layout& layout) {
    sync(layout);
    if (settled(layout)) return true;
    auto page = compose(document, layout);
    if (valid_ == pages_.size()) pages_.push_back(std::move(page));
    else pages_[valid_] = std::move(page);
    ++valid_;
    const bool complete = settled(layout);
    total_hint_ = complete ? valid_ : std::max(total_hint_, valid_);
    return complete;
}

// Pagination and field widths converge in short batches while no key is waiting.
bool PageView::adjust_fields(const Document& document, Layout& layout, size_t budget) {
    sync(layout);
    while (budget-- && field_checked_ < layout.line_count()) {
        const size_t index = field_checked_++;
        const auto& line = layout.line(index);
        if (!layout.has_fields(line.paragraph)) continue;
        const auto place = locate(index, document, layout);
        if (layout.hint_page_fields(document, index, place.page)) { sync(layout); return false; }
    }
    return field_checked_ >= layout.line_count();
}

// Page bounds are sorted by reading order even when their columns share screen rows.
PageLine PageView::locate(size_t line, const Document& document, const Layout& layout) {
    sync(layout);
    line = std::min(line, layout.line_count() - 1);
    while (!valid_ || (pages_[valid_ - 1].next <= line && !settled(layout))) settle_some(document, layout);
    const auto end = pages_.begin() + static_cast<std::ptrdiff_t>(valid_);
    const auto found = std::upper_bound(pages_.begin(), end, line,
        [](size_t wanted, const ViewPage& page) { return wanted < page.next; });
    return found->lines[line - found->first];
}

// Visible-page lookup never forces the unseen tail to be paginated.
size_t PageView::top_row(size_t line, const Document& document, const Layout& layout) {
    const auto text = locate(line, document, layout);
    size_t row = text.row;
    // Only rows directly above, in the same column, belong in view together with the text.
    const size_t first = layout.first_shown_with(line);
    while (line > first) {
        const auto above = locate(--line, document, layout);
        if (above.page != text.page || above.left != text.left || above.row + 1 != row) break;
        row = above.row;
    }
    const size_t edge = at_row(row, document, layout).top;
    return row == edge + 1 ? edge : row;
}

const ViewPage& PageView::at_row(size_t row, const Document& document, const Layout& layout) {
    sync(layout);
    while (!valid_ || (pages_[valid_ - 1].top + static_cast<size_t>(pages_[valid_ - 1].height + 4) <= row && !settled(layout)))
        settle_some(document, layout);
    const auto end = pages_.begin() + static_cast<std::ptrdiff_t>(valid_);
    auto found = std::upper_bound(pages_.begin(), end, row,
        [](size_t wanted, const ViewPage& page) { return wanted < page.top; });
    return *--found;
}

// Read a page in section, column and row order without sorting or copying its lines.
size_t PageView::vertical_target(size_t line, bool forward, const Document& document, const Layout& layout) {
    const auto current = locate(line, document, layout);
    const auto key = [](const PageLine& place) { return std::tuple(place.band, place.left, place.row); };
    const auto& page = at_row(current.row, document, layout);
    const PageLine* best = nullptr;
    for (const auto& candidate : page.lines) {
        const auto& text = layout.line(candidate.line);
        if (text.blank || text.footnotes) continue;
        const bool beyond = forward ? key(candidate) > key(current) : key(candidate) < key(current);
        if (beyond && (!best || (forward ? key(candidate) < key(*best) : key(candidate) > key(*best)))) best = &candidate;
    }
    if (best) return best->line;
    if ((forward && page.next >= layout.line_count()) || (!forward && !page.first)) return line;
    size_t adjacent_row = forward ? page.top + static_cast<size_t>(page.height + 4) : page.top - 1;
    while (true) {
        const auto& adjacent = at_row(adjacent_row, document, layout);
        for (const auto& candidate : adjacent.lines) {
            const auto& text = layout.line(candidate.line);
            if (text.blank || text.footnotes) continue;
            if (!best || (forward ? key(candidate) < key(*best) : key(candidate) > key(*best))) best = &candidate;
        }
        if (best) return best->line;
        // Odd/even section starts can leave an empty sheet between text pages.
        if (forward && adjacent.next < layout.line_count()) adjacent_row = adjacent.top + static_cast<size_t>(adjacent.height + 4);
        else if (!forward && adjacent.top) adjacent_row = adjacent.top - 1;
        else break;
    }
    return line;
}

// Choose the closest row and column on the destination screen, skipping decorations.
size_t PageView::screen_target(size_t line, long rows, const Document& document, const Layout& layout) {
    const auto current = locate(line, document, layout);
    const size_t target = static_cast<size_t>(std::max(0L, static_cast<long>(current.row) + rows));
    const ViewPage* page = &at_row(target, document, layout);
    // An inserted odd/even sheet has no cursor position; continue to the next text page.
    while (page->lines.empty()) {
        if (rows > 0 && page->next < layout.line_count())
            page = &at_row(page->top + static_cast<size_t>(page->height + 4), document, layout);
        else if (rows < 0 && page->top) page = &at_row(page->top - 1, document, layout);
        else return line;
    }
    size_t best = line;
    long distance = std::numeric_limits<long>::max();
    for (const auto& candidate : page->lines) {
        const auto& text_line = layout.line(candidate.line);
        if (text_line.blank || text_line.footnotes) continue;
        const long measured = std::abs(static_cast<long>(candidate.row) - static_cast<long>(target)) * 4096 +
            std::abs(candidate.left - current.left);
        if (measured < distance) { best = candidate.line; distance = measured; }
    }
    // On a page that ends early the nearest text can be where the cursor already is: go on to the next page with text.
    const size_t reached = locate(best, document, layout).row;
    if (rows > 0 ? reached > current.row : reached < current.row) return best;
    while (rows > 0 ? page->next < layout.line_count() : page->top > 0) {
        page = &at_row(rows > 0 ? page->top + static_cast<size_t>(page->height + 4) : page->top - 1, document, layout);
        std::optional<size_t> first, last;
        for (const auto& candidate : page->lines) {
            const auto& text_line = layout.line(candidate.line);
            if (text_line.blank || text_line.footnotes) continue;
            if (!first) first = candidate.line;
            last = candidate.line;
        }
        if (first) return rows > 0 ? *first : *last;
    }
    return best;
}

} // namespace ep
