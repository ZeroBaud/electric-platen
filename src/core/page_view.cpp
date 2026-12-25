#include "core/page_flow.hpp"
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
        if (!character_value(document.shown_char_format(paragraph, offset), CharacterField::Hidden)) return {};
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
    const int page_width = layout_width_ && positioned_paragraph(doc.shown_para_format(paragraph_index)) ?
        position_width(doc, paragraph_index, paragraph_columns_[paragraph_index]) : paragraph_columns_[paragraph_index];
    // The caption uses the same wrapping engine but begins below the box.
    auto paragraph_lines = printer_ ?
        expanded_lines(doc, paragraph_index, paragraph_layout(doc.shown_para_format(paragraph_index)), left, right, left, picture.end) :
        wrap(doc[paragraph_index].substr(picture.end), paragraph_index, static_cast<size_t>(page_width - left - right));
    if (!printer_) for (auto& line : paragraph_lines) line.start += picture.end;
    // Ten cells and six lines per inch; a picture wider than its column shrinks in proportion.
    constexpr int lines_per_inch = 6, per_inch = 1000;
    const int cells_per_inch = 1440 / unit_;
    const int available = page_width - left - right;
    const bool shrink = picture.width * cells_per_inch > available * per_inch;
    const int wanted_width = shrink ? available : (picture.width * cells_per_inch + per_inch / 2) / per_inch;
    // Heights go up to a million thousandths, so shrinking needs the longer type.
    const long long divisor = shrink ? static_cast<long long>(picture.width) * cells_per_inch : per_inch;
    const long long height = static_cast<long long>(picture.height) * lines_per_inch * (shrink ? available : 1);
    const size_t minimum_width = std::max(picture.name.size() + 4, std::max(picture.size.size() + 2, size_t(16))) * static_cast<size_t>(144 / unit_);
    const size_t box_width = std::min(static_cast<size_t>(available),
        std::max(minimum_width, static_cast<size_t>(wanted_width)));
    const size_t box_height = std::max<size_t>(5, static_cast<size_t>((height + divisor / 2) / divisor));
    // The box stands where its paragraph's alignment puts it; 1 is centered and 2 is right.
    const int alignment = paragraph_value(doc.shown_para_format(paragraph_index), ParagraphField::Alignment);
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
    int width = std::max(page.columns, 1) * (144 / unit_), height = std::max(page.body_lines(), 1);
    SectionGeometry geometry;
    geometry.height = height;
    if (printer_) {
        geometry.paper_width = geometry.paper_twips;
        geometry.left_margin = geometry.left_twips;
    }
    const auto across = [&](int twips) { return (twips + unit_ / 2) / unit_; };
    // Recalculate dimensions only at section boundaries, preserving Draft's build cost.
    const auto measure = [&](const SectionProperties& properties) {
        width = std::max(1, across(properties.column_width));
        height = std::max(1, (properties.text_height + 120) / 240);
        geometry = SectionGeometry{};
        geometry.count = std::clamp(static_cast<int>(properties.columns), 1, 16);
        geometry.gap = across(properties.column_spacing);
        geometry.height = std::clamp(height, 1, 600);
        geometry.start = properties.break_kind;
        geometry.width = width;
        geometry.top_margin = (properties.top_margin + 120) / 240;
        geometry.left_margin = across(properties.left_margin);
        geometry.paper_width = across(properties.page_width);
        geometry.paper_twips = properties.page_width;
        geometry.left_twips = properties.left_margin;
        geometry.text_twips = geometry.count * properties.column_width + (geometry.count - 1) * properties.column_spacing;
        geometry.column_twips = properties.column_width;
        geometry.paper_height = (properties.page_height + 120) / 240;
        geometry.header_row = (properties.header_top + 120) / 240;
        geometry.footer_row = (properties.footer_top + 120) / 240;
        if (!page.layout_width) return;
        const int text_width = geometry.count * properties.column_width + (geometry.count - 1) * properties.column_spacing;
        geometry.numbers = {static_cast<unsigned char>(page_number_value(properties, PageNumberField::Place)),
                            static_cast<unsigned char>(properties.page_number_alignment),
                            static_cast<unsigned char>(properties.page_number_format), properties.first_page_number,
                            properties.page_number_left - properties.left_margin, std::max(1, text_width),
                            properties.page_number_top};
        // Rounded up, two columns can be a character wider than the page; the last letters would be cut.
        const int page_cells = across(text_width);
        if (width * geometry.count + geometry.gap * (geometry.count - 1) > page_cells)
            width = std::max(1, (page_cells - geometry.gap * (geometry.count - 1)) / geometry.count);
        // The page keeps its printed width whatever the window's size, so lines break as on paper.
        geometry.width = width;
        const int whole = width * geometry.count + geometry.gap * (geometry.count - 1);
        geometry.left_margin = static_cast<int>(static_cast<long long>(properties.left_margin) * whole / std::max(1, text_width));
        geometry.paper_width = static_cast<int>(static_cast<long long>(properties.page_width) * whole / std::max(1, text_width));
    };
    if (document.has_section_table || document.has_final_section || !page.columns) measure(document.shown_final_section());
    else { // The same margin on both sides.
        geometry.text_twips = geometry.column_twips = page.columns * 144;
        geometry.left_twips = std::max(0, (geometry.paper_twips - geometry.text_twips) / 2);
        geometry.left_margin = (geometry.left_twips + unit_ / 2) / unit_;
    }
    geometry.width = width;
    section_starts_.assign(document.size(), 0);
    widths.assign(document.size(), 0);
    heights.assign(document.size(), 0);
    paragraph_twips_.assign(document.size(), 0);
    if (page.layout_width) {
        sections_.assign(std::vector<SectionGeometry>(document.size()));
        view_field_pages_.assign(std::vector<std::vector<size_t>>(document.size()));
    }
    size_t section_identity = 0;
    // Section properties belong to their ending marker (Word SEP, MS 1989 pp. 27–29).
    for (size_t paragraph = document.size(); paragraph-- > 0;) {
        if (document.section_breaks(paragraph)) {
            measure(document.shown_section_format(*std::find_if(document[paragraph].begin(), document[paragraph].end(), is_section_break)));
            ++section_identity;
        }
        geometry.identity = section_identity;
        section_starts_[paragraph] = static_cast<unsigned char>(geometry.start);
        const auto& format = document.shown_para_format(paragraph);
        const bool running = format.size() > 16 && (static_cast<unsigned char>(format[16]) & 15);
        widths[paragraph] = running && page.layout_width ? width * geometry.count + geometry.gap * (geometry.count - 1) : width;
        heights[paragraph] = height;
        paragraph_twips_[paragraph] = running && page.layout_width ? geometry.text_twips : geometry.column_twips;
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
        if (document[paragraph][offset] != 1 || !is_field(document.shown_char_format(paragraph, offset))) continue;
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
    same_page_shape_ = false;
    unchanged_tail_ = static_cast<size_t>(-1);
    ++revision_;
    return true;
}

// An edit can rebalance its whole page, so invalidate from that page's beginning.
void PageView::sync(const Layout& layout) {
    if (revision_ == layout.revision()) return;
    cursor_page_ = static_cast<size_t>(-1);
    const size_t changed = layout.revision() == revision_ + 1 ? layout.changed_from() : 0;
    field_checked_ = std::min(field_checked_, changed);
    // A content edit which leaves pagination unchanged needn't rebuild ordinary page rectangles.
    if (layout.revision() == revision_ + 1 && layout.same_page_shape() &&
        layout.positioned_paragraphs().empty() && layout.running_paragraphs().empty()) {
        revision_ = layout.revision();
        return;
    }
    shape_candidate_ = layout.revision() == revision_ + 1 && layout.same_page_shape();
    if (layout.revision() != revision_ + 1) wrapped_rows_.clear(); // Another document or screen width.
    reusable_ = layout.revision() == revision_ + 1 ? valid_ : 0;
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
    if (valid_ < reusable_) page.band_heights = pages_[valid_].band_heights;
    page.first = page.next = valid_ ? pages_[valid_ - 1].next : 0;
    page.first_spacing = valid_ ? pages_[valid_ - 1].next_spacing : 0;
    page.first_offset = valid_ ? pages_[valid_ - 1].next_offset : 0;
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
    const bool positioned = std::any_of(layout.positioned_paragraphs().begin(), layout.positioned_paragraphs().end(),
        [&](size_t paragraph) { return layout.section_for(paragraph).identity == section.identity; });
    page.body_top = running || positioned ? std::max(1, section.top_margin) : 1;
    if (running || positioned) page.height = std::max(section.paper_height, section.height + page.body_top);
    page.body_height = section.height;
    add_running(page, document, layout, starts_section);
    // A frame near the top of the page is almost surely on it. Then the first pass needs only the frames.
    const auto frame = std::lower_bound(layout.positioned_paragraphs().begin(), layout.positioned_paragraphs().end(),
        layout.line(page.first).paragraph);
    const auto frame_before = [&](size_t line) {
        return frame != layout.positioned_paragraphs().end() && layout.paragraph_line(*frame) < line;
    };
    const bool expected = page.first_offset || frame_before(page.first + static_cast<size_t>(std::max(1, page.body_height)));
    compose_sections(page, document, layout, {}, layout.line_count(), expected);
    page.wrapped = &wrapped_rows_;
    if (page.first_offset || frame_before(page.next)) resolve_frames(page, document, layout);
    else if (expected) compose_sections(page, document, layout, {}, layout.line_count());
    page.wrapped = nullptr;
    map_running_sources(page, layout);
    if (!layout.running_paragraphs().empty()) page.ordered = false;
    return page;
}

// Discover anchors and retry the same section pass with their fixed page rectangles.
void PageView::resolve_frames(ViewPage& page, const Document& document, const Layout& layout) const {
    page.ordered = false;
    auto frames = page_frames(page, document, layout);
    size_t limit = layout.line_count();
    // An exclusion can push its own anchor onto the next sheet. Cut only earlier,
    // so an oversized or conflicting object cannot make page discovery oscillate.
    for (size_t attempt = 0; attempt <= layout.positioned_paragraphs().size() + 1; ++attempt) {
        compose_sections(page, document, layout, frames, limit);
        size_t cut = limit;
        for (const auto& obstacle : frames)
            if (obstacle.first >= page.next) cut = std::min(cut, obstacle.first);
        if (cut < limit) {
            limit = cut;
            std::erase_if(frames, [&](const auto& obstacle) { return obstacle.first >= limit; });
            continue;
        }
        // Measuring is only worth its time if the page took in a paragraph with a position that isn't known yet.
        const auto& positioned = layout.positioned_paragraphs();
        const auto unknown = std::upper_bound(positioned.begin(), positioned.end(), frames.empty() ? 0 : frames.back().last_paragraph);
        if (!frames.empty() && (unknown == positioned.end() || layout.paragraph_line(*unknown) >= page.next)) break;
        auto discovered = page_frames(page, document, layout);
        bool added = false;
        for (const auto& obstacle : discovered) {
            const auto known = std::find_if(frames.begin(), frames.end(), [&](const auto& candidate) {
                return candidate.paragraph == obstacle.paragraph;
            });
            if (known == frames.end()) {
                frames.push_back(obstacle); added = true;
            } else if (obstacle.end > known->end) {
                known->end = obstacle.end; known->height = obstacle.height;
                known->last_paragraph = obstacle.last_paragraph; added = true;
            }
        }
        if (!added) break;
        std::sort(frames.begin(), frames.end(), [](const auto& left, const auto& right) { return left.paragraph < right.paragraph; });
    }
    page.frames = std::move(frames);
}

// Reuse a stale slot rather than freeing every later page when somebody types.
bool PageView::settle_some(const Document& document, const Layout& layout) {
    sync(layout);
    if (settled(layout)) return true;
    if (shape_candidate_ && valid_ < reusable_ && reuse_page(pages_[valid_], document, layout)) {
        ++valid_;
        count_layout_work(&LayoutWork::reused_pages);
        // The text after this page is untouched, and so are the pages that hold it.
        if (pages_[valid_ - 1].next >= layout.edited_end()) valid_ = reusable_;
        if (valid_ == reusable_) shape_candidate_ = false;
        return settled(layout);
    }
    shape_candidate_ = false;
    auto page = compose(document, layout);
    // Once the changed page ends at the old boundary, untouched later pages still
    // own the right fragments. Do not rewrap them on the next idle or scrolling step.
    const bool rejoins = valid_ < reusable_ && page.next >= layout.unchanged_tail() &&
        page.next == pages_[valid_].next && page.next_offset == pages_[valid_].next_offset &&
        page.next_spacing == pages_[valid_].next_spacing &&
        page.number == pages_[valid_].number && page.top == pages_[valid_].top && page.height == pages_[valid_].height;
    if (valid_ == pages_.size()) pages_.push_back(std::move(page));
    else pages_[valid_] = std::move(page);
    ++valid_;
    if (rejoins) valid_ = reusable_;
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
    if (!layout.positioned_paragraphs().empty())
        return locate(Position{layout.line(line).paragraph, layout.line(line).start}, document, layout);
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
    // Ordinary pages are already in visual order. Scrolling needn't search their other rows.
    if (page.ordered && line >= page.first && line < page.next) {
        size_t index = line - page.first;
        while (forward ? index + 1 < page.lines.size() : index > 0) {
            index = forward ? index + 1 : index - 1;
            const auto& candidate = page.lines[index];
            const auto& text = layout.line(candidate.line);
            if (!text.blank && !text.footnotes) return candidate.line;
        }
    }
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
