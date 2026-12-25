// Keep a page as it stands when an edit only changed letters: rewrap the edited paragraph's
// rows beside a frame, and lay the page out again only if one of them no longer fits its place.
#include "core/page_flow.hpp"
#include <algorithm>

namespace ep {
Line WrappedRows::row(const Document& document, const Layout& layout, size_t paragraph, size_t start, int width) {
    // Fields can change without their paragraph changing.
    if (layout.has_fields(paragraph)) return layout.wrap_fragment(document, paragraph, start, width);
    const auto stamp = document.stamp(paragraph);
    for (const auto& known : rows_) if (known.stamp == stamp && known.line.start == start && known.width == width) {
        Line line = known.line;
        line.paragraph = paragraph; // Paragraphs added or removed before it renumber it.
        return line;
    }
    constexpr size_t enough = 64; // More rows than stand beside the frames of a page.
    Row fresh{stamp, width, layout.wrap_fragment(document, paragraph, start, width)};
    if (rows_.size() < enough) rows_.push_back(fresh);
    else {
        rows_[oldest_] = fresh;
        oldest_ = (oldest_ + 1) % enough;
    }
    return std::move(fresh.line);
}

bool PageView::reuse_page(ViewPage& page, const Document& document, const Layout& layout) {
    if (!layout.running_paragraphs().empty()) return false;
    if (page.first_offset || page.next_offset || page.first_spacing || page.next_spacing) return false;
    const auto& positioned = layout.positioned_paragraphs();
    const auto source = std::lower_bound(positioned.begin(), positioned.end(),
        layout.line(layout.edited_first()).paragraph);
    const bool new_frame_edited = source != positioned.end() && layout.paragraph_line(*source) < layout.edited_end();
    const bool old_frame_edited = std::any_of(page.frames.begin(), page.frames.end(), [&](const FrameObstacle& frame) {
        return frame.first < layout.edited_end() && frame.end > layout.edited_first();
    });
    if ((new_frame_edited || old_frame_edited) && page_frames(page, document, layout) != page.frames) return false;
    struct Replacement { size_t place; Line text; size_t base; };
    std::vector<Replacement> replacements;
    size_t previous_paragraph = static_cast<size_t>(-1), offset = 0;
    bool finished = true;
    for (size_t index = 0; index < page.lines.size(); ++index) {
        const auto& place = page.lines[index];
        if (!place.fragment) continue;
        const auto& old = *place.fragment;
        const size_t first = layout.paragraph_line(old.paragraph);
        const size_t end = layout.paragraph_line(old.paragraph + 1);
        if (end <= layout.edited_first() || first >= layout.edited_end()) continue;
        // Cross-page fragments and generated spacing need a full flow pass.
        if (old.blank || old.footnotes || old.picture_row) return false;
        if (old.paragraph != previous_paragraph) {
            if (!finished || first < page.first || end > page.next) return false;
            previous_paragraph = old.paragraph;
            offset = layout.line(place.line).start;
        }
        auto fresh = wrapped_rows_.row(document, layout, old.paragraph, offset, place.width);
        if (fresh.last != old.last || fresh.column_break != old.column_break) return false;
        offset = fresh.start + fresh.length;
        finished = fresh.last;
        const size_t base = layout.line_of({old.paragraph, fresh.start});
        replacements.push_back({index, std::move(fresh), base});
    }
    if (!finished) return false;
    // Commit only after every row agrees. A failed check leaves the old page intact.
    // The page owns these lines and never shares them with a reader that keeps them, so they may change.
    for (auto& replacement : replacements) {
        auto& place = page.lines[replacement.place];
        *const_cast<Line*>(place.fragment) = std::move(replacement.text);
        place.line = replacement.base;
    }
    return true;
}
} // namespace ep
