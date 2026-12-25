// Fixed-cell placement and exclusion rectangles. Stored text and formatting never change here.
#include "core/page_flow.hpp"
#include "core/formatting.hpp"
#include <algorithm>
#include <tuple>
#include <limits>

namespace ep {
void Layout::update_positions(const Document& document, size_t before, size_t old_end, size_t new_end) {
    if (old_end == new_end) {
        bool same = true;
        for (size_t paragraph = before; paragraph < new_end; ++paragraph)
            same = same && positioned_paragraph(document.shown_para_format(paragraph)) ==
                std::binary_search(positioned_paragraphs_.begin(), positioned_paragraphs_.end(), paragraph);
        if (same) return;
    }
    std::erase_if(positioned_paragraphs_, [&](size_t paragraph) { return paragraph >= before && paragraph < old_end; });
    for (auto& paragraph : positioned_paragraphs_) if (paragraph >= old_end) paragraph = paragraph - old_end + new_end;
    for (size_t paragraph = before; paragraph < new_end; ++paragraph)
        if (positioned_paragraph(document.shown_para_format(paragraph))) positioned_paragraphs_.push_back(paragraph);
    std::sort(positioned_paragraphs_.begin(), positioned_paragraphs_.end());
}
int Layout::position_width(const Document& document, size_t paragraph, int column_width) const {
    const auto& bytes = document.shown_para_format(paragraph);
    const auto& geometry = sections_[paragraph];
    const int whole = geometry.width * geometry.count + geometry.gap * (geometry.count - 1);
    const int value = position_value(bytes, PositionField::Width);
    const int widest = 1000 * (144 / unit_);
    if (value > 0) return std::clamp(static_cast<int>(static_cast<long long>(value) * whole / std::max(1, geometry.text_twips)), 1, widest);
    if (value == -91) return std::min(widest, 2 * column_width + geometry.gap);
    if (value == -92) return std::min(widest, whole);
    if (value == -93) if (const auto picture = picture_place(document, paragraph))
        return std::clamp(static_cast<int>(static_cast<long long>(picture->width) * 1440 * whole /
            (1000LL * std::max(1, geometry.text_twips))), 1, widest);
    return column_width; // Omitted width, one column, or a graphic width without a graphic.
}
namespace {
bool same_position(const Document& document, const Layout& layout, size_t first, size_t second) {
    if (!document[first].empty() && is_break(document[first].back())) return false;
    if (layout.section_for(first).identity != layout.section_for(second).identity) return false;
    for (auto field : {PositionField::Horizontal, PositionField::HorizontalFrom, PositionField::Vertical,
            PositionField::VerticalFrom, PositionField::Width, PositionField::Distance})
        if (position_value(document.shown_para_format(first), field) != position_value(document.shown_para_format(second), field)) return false;
    return true;
}
int axis(int value, int start, int extent, int size, int scale, int denominator, bool horizontal) {
    if (value >= 0) return start + static_cast<int>(static_cast<long long>(value) * scale / std::max(1, denominator));
    if (value == (horizontal ? -81 : -72)) return start + (extent - size) / 2;
    if (value == (horizontal ? -82 : -73)) return start + extent - size;
    return start; // Left/Top; other imported choices have a conservative screen fallback.
}
// Keep the frame's page coordinates independent of the trial height used to balance body columns.
FrameObstacle measure_frame(const ViewPage& page, const Document& document, const Layout& layout,
                            size_t paragraph, size_t first, size_t end) {
    const auto& geometry = layout.section_for(paragraph);
    const auto& bytes = document.shown_para_format(paragraph);
    const auto anchor = std::find_if(page.lines.begin(), page.lines.end(), [&](const auto& place) { return place.line == first; });
    const int column = anchor == page.lines.end() ? 0 : std::clamp((anchor->left - 2) / (geometry.width + geometry.gap), 0, geometry.count - 1);
    const int whole = geometry.count * geometry.width + (geometry.count - 1) * geometry.gap;
    const int paper_left = 2 - geometry.left_margin, paper_top = 0;
    const int horizontal_from = position_value(bytes, PositionField::HorizontalFrom), vertical_from = position_value(bytes, PositionField::VerticalFrom);
    const int width = layout.frame_width(document, paragraph);
    const int height = static_cast<int>(end - first);
    const int horizontal_start = horizontal_from == 2 ? paper_left : horizontal_from == 1 ? 2 : 2 + column * (geometry.width + geometry.gap);
    const int horizontal_extent = horizontal_from == 2 ? geometry.paper_width : horizontal_from == 1 ? whole : geometry.width;
    const int vertical_start = vertical_from == 1 ? paper_top : geometry.top_margin;
    const int vertical_extent = vertical_from == 1 ? geometry.paper_height : geometry.height;
    // Odd pages lie on the right: their inside edge is the left one.
    int horizontal = position_value(bytes, PositionField::Horizontal);
    if (horizontal == -83 || horizontal == -84) horizontal = (horizontal == -83) == (page.number % 2 == 1) ? -80 : -82;
    const int left = axis(horizontal, horizontal_start, horizontal_extent, width, whole, geometry.text_twips, true);
    const bool continued_block = first == page.first && paragraph &&
        positioned_paragraph(document.shown_para_format(paragraph - 1)) && same_position(document, layout, paragraph - 1, paragraph);
    const int top = continued_block ? page.body_top :
        axis(position_value(bytes, PositionField::Vertical), vertical_start, vertical_extent, height, 1, 240, false);
    const int gap = std::max(0, position_value(bytes, PositionField::Distance));
    return {paragraph, first, end, paragraph, std::clamp(left, 2, 2 + whole - 1),
        std::clamp(top, 0, page.height), width, height,
        static_cast<int>((static_cast<long long>(gap) * whole + geometry.text_twips - 1) / std::max(1, geometry.text_twips)),
        (gap + 239) / 240};
}

}

// Coordinates are measured once per page, before balancing tries shorter section bands.
std::vector<FrameObstacle> page_frames(const ViewPage& page, const Document& document, const Layout& layout) {
    const size_t limit = page.next;
    std::vector<FrameObstacle> frames;
    const auto& sources = layout.positioned_paragraphs();
    for (auto source = std::lower_bound(sources.begin(), sources.end(), layout.line(page.first).paragraph); source != sources.end(); ++source) {
        const auto paragraph = *source;
        const size_t first = layout.paragraph_line(paragraph), end = layout.paragraph_line(paragraph + 1);
        if (first >= limit) break;
        if (first < page.first) continue;
        frames.push_back(measure_frame(page, document, layout, paragraph, first, end));
    }
    // A page which starts inside an oversized frame continues it at the body top, without losing source rows.
    const auto& beginning = layout.line(page.first);
    if (positioned_paragraph(document.shown_para_format(beginning.paragraph)) && layout.paragraph_line(beginning.paragraph) < page.first) {
        const size_t end = layout.paragraph_line(beginning.paragraph + 1);
        frames.push_back({beginning.paragraph, page.first, end, beginning.paragraph, 2, page.body_top,
            layout.frame_width(document, beginning.paragraph), static_cast<int>(end - page.first), 0, 0});
    }
    std::sort(frames.begin(), frames.end(), [](const auto& left, const auto& right) {
        return left.paragraph < right.paragraph;
    });
    // Consecutive paragraphs at the same position form one block. NEWS uses an
    // empty paragraph for its upper title rule, followed by the title and lower rule.
    // A continued first paragraph was added after the forward scan. It can still
    // share its block with the following positioned paragraphs on this sheet.
    std::vector<FrameObstacle> blocks;
    for (const auto& frame : frames) {
        if (!blocks.empty() && blocks.back().last_paragraph + 1 == frame.paragraph &&
            same_position(document, layout, blocks.back().last_paragraph, frame.paragraph)) {
            const bool continued = layout.paragraph_line(blocks.back().paragraph) < blocks.back().first;
            const int continued_top = blocks.back().top;
            blocks.back() = measure_frame(page, document, layout, blocks.back().paragraph, blocks.back().first, frame.end);
            blocks.back().last_paragraph = frame.last_paragraph;
            if (continued) blocks.back().top = continued_top;
        } else blocks.push_back(frame);
    }
    return blocks;
}

} // namespace ep
