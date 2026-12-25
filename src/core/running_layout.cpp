// Sparse running sources keep repetition out of ordinary paragraph wrapping.
#include "core/formatting.hpp"
#include "core/page_view.hpp"
#include <algorithm>

namespace ep {
// Only the edited interval is inspected; paragraph shifts touch running sources alone.
void Layout::update_running(const Document& document, size_t before, size_t old_end, size_t new_end) {
    if (old_end == new_end) {
        bool same = true;
        for (size_t paragraph = before; paragraph < new_end; ++paragraph) {
            const auto& format = document.shown_para_format(paragraph);
            const bool running = format.size() > 16 && (static_cast<unsigned char>(format[16]) & 15);
            same = same && running == std::binary_search(running_paragraphs_.begin(), running_paragraphs_.end(), paragraph);
        }
        if (same) return;
    }
    std::erase_if(running_paragraphs_, [&](size_t paragraph) { return paragraph >= before && paragraph < old_end; });
    for (auto& paragraph : running_paragraphs_)
        if (paragraph >= old_end) paragraph = paragraph - old_end + new_end;
    for (size_t paragraph = before; paragraph < new_end; ++paragraph) {
        const auto& format = document.shown_para_format(paragraph);
        if (format.size() > 16 && (static_cast<unsigned char>(format[16]) & 15)) running_paragraphs_.push_back(paragraph);
    }
    std::sort(running_paragraphs_.begin(), running_paragraphs_.end());
}

// First-page choice overrides parity there; later pages use their printed odd/even number.
void PageView::add_running(ViewPage& page, const Document& document, const Layout& layout, bool first) const {
    if (page.first >= layout.line_count()) return;
    const auto& section = layout.section_for(layout.line(page.first).paragraph);
    int header_used = 0, footer_used = 0;
    for (const size_t paragraph : layout.running_paragraphs()) {
        if (layout.section_for(paragraph).identity != section.identity) continue;
        const size_t begin = layout.paragraph_line(paragraph), end = layout.paragraph_line(paragraph + 1);
        const auto flags = layout.line(begin).running;
        const bool enabled = first ? (flags & 8) != 0 : (flags & (page.number % 2 ? 2 : 4)) != 0;
        int& used = flags & 1 ? footer_used : header_used;
        const int top = (flags & 1 ? section.footer_row : section.header_row) + used;
        // One measured from the edge of the paper moves out by the margin, as far as the sheet shows.
        int shift = 0;
        const auto& format = document.shown_para_format(paragraph);
        if (header_value(format, HeaderField::FromEdge)) {
            shift = section.left_margin;
            for (size_t line = begin; line < end; ++line)
                if (!layout.line(line).blank) shift = std::min(shift, static_cast<int>(layout.line(line).origin));
        }
        for (size_t line = begin; line < end; ++line) {
            const size_t row = page.top + static_cast<size_t>(std::clamp(top + static_cast<int>(line - begin), 0, page.height));
            PageLine place{line, row, 2 - shift, layout.columns_for(paragraph), page.number, -1};
            if (enabled && !layout.line(line).break_rule) page.running.push_back(place);
        }
        if (enabled) used += static_cast<int>(end - begin);
    }
    if (!page.running.empty()) {
        const int body_bottom = std::min(page.body_top + section.height,
            footer_used ? section.footer_row : page.height);
        page.body_top = std::max(page.body_top, header_used ? section.header_row + header_used : page.body_top);
        page.body_height = std::max(1, body_bottom - page.body_top);
    }
}

// Suppressed sources retain a navigation location, while only enabled repetitions carry ink.
void PageView::map_running_sources(ViewPage& page, const Layout& layout) const {
    for (auto& source : page.lines) {
        const auto& line = layout.line(source.line);
        if (!line.running || line.break_rule) continue;
        const auto repeated = std::find_if(page.running.begin(), page.running.end(),
            [&](const PageLine& place) { return place.line == source.line; });
        if (repeated != page.running.end()) source = *repeated;
        else {
            const auto& section = layout.section_for(line.paragraph);
            source.row = page.top + static_cast<size_t>(std::clamp(line.running & 1 ? section.footer_row : section.header_row, 0, page.height));
            source.width = layout.columns_for(line.paragraph);
        }
    }
}
} // namespace ep
