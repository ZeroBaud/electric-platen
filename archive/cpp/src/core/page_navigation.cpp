// Finding a place on a page and moving between places, also where text runs beside a frame.
#include "core/page_flow.hpp"
#include <algorithm>
#include <tuple>
#include <limits>
#include <cstdlib>

namespace ep {
namespace {
auto navigation_key(const PageLine& place, const Layout& layout) {
    const auto& geometry = layout.section_for(place.text(layout).paragraph);
    const int column = std::max(0, place.left - 2) / std::max(1, geometry.width + geometry.gap);
    return std::tuple(place.band, column, place.row, place.left);
}
}
// The first Up or Down on a page puts its rectangles in visual order; typing never pays for it.
static void index_navigation(const ViewPage& page, const Layout& layout) {
    if (!page.navigation.empty()) return;
    for (size_t index = 0; index < page.lines.size(); ++index) {
        const auto& text = page.lines[index].text(layout);
        if (!text.blank && !text.footnotes) page.navigation.push_back(index);
    }
    std::stable_sort(page.navigation.begin(), page.navigation.end(), [&](size_t first, size_t second) {
        return navigation_key(page.lines[first], layout) < navigation_key(page.lines[second], layout);
    });
}

// A frame can split one base line over several physical rows and even sheets.
PageLine PageView::locate(Position position, const Document& document, const Layout& layout) {
    sync(layout);
    position = document.clamp(position);
    if (layout.positioned_paragraphs().empty()) return locate(layout.line_of(position), document, layout);
    const size_t line = layout.line_of(position);
    const auto beyond = [&](const ViewPage& page) {
        return page.next > line || (page.next == line && page.next_offset > position.offset);
    };
    while (!valid_ || (!beyond(pages_[valid_ - 1]) && !settled(layout))) settle_some(document, layout);
    const auto end = pages_.begin() + static_cast<std::ptrdiff_t>(valid_);
    const auto found = std::upper_bound(pages_.begin(), end, std::pair{line, position.offset},
        [](const auto& wanted, const ViewPage& page) { return wanted < std::pair{page.next, page.next_offset}; });
    const auto& page = found == end ? pages_[valid_ - 1] : *found;
    // Ordinary pages retain their constant-time rectangle lookup.
    if (page.ordered && !page.first_offset && !page.next_offset && page.lines.size() == page.next - page.first &&
        line >= page.first && line < page.next && !page.lines[line - page.first].fragment)
        return page.lines[line - page.first];
    const size_t page_index = static_cast<size_t>(&page - pages_.data());
    const auto contains = [&](const PageLine& place) {
        const auto& text = place.text(layout);
        return text.paragraph == position.paragraph && !text.blank && !text.footnotes && !text.picture_row &&
            position.offset >= text.start && (position.offset < text.start + text.length ||
                (text.last && position.offset == text.start + text.length));
    };
    if (cursor_page_ == page_index && cursor_place_ < page.lines.size() && contains(page.lines[cursor_place_]))
        return page.lines[cursor_place_];
    const PageLine* best = nullptr;
    const auto paragraph_begin = std::lower_bound(page.lines.begin(), page.lines.end(), position.paragraph,
        [&](const PageLine& place, size_t paragraph) { return place.text(layout).paragraph < paragraph; });
    for (auto candidate = paragraph_begin; candidate != page.lines.end(); ++candidate) {
        const auto& place = *candidate;
        const auto& text = place.text(layout);
        if (text.paragraph != position.paragraph) break;
        if (text.blank || text.footnotes) continue;
        if (position.offset >= text.start && (position.offset < text.start + text.length ||
            (text.last && position.offset == text.start + text.length) || text.picture_row)) best = &place;
    }
    if (best) {
        cursor_page_ = page_index;
        cursor_place_ = static_cast<size_t>(best - page.lines.data());
    }
    return best ? *best : page.lines.front();
}

size_t PageView::column(Position position, const Document& document, const Layout& layout) {
    const auto place = locate(position, document, layout);
    const auto& text = place.text(layout);
    if (!place.fragment) return layout.screen_column(place.line, position.offset);
    const size_t offset = std::clamp(position.offset, text.start, text.start + text.length) - text.start;
    return text.columns.empty() ? text.origin + offset : text.columns[offset];
}
Position PageView::position_at(const PageLine& place, size_t column, const Document&, const Layout& layout) const {
    if (!place.fragment) return layout.position_at(place.line, column);
    const auto& text = *place.fragment;
    size_t offset = column > text.origin ? column - text.origin : 0;
    if (!text.columns.empty()) {
        const auto found = std::lower_bound(text.columns.begin(), text.columns.end(), column);
        offset = static_cast<size_t>(found - text.columns.begin());
    }
    const size_t maximum = text.length && !text.last ? text.length - 1 : text.length;
    return {text.paragraph, text.start + std::min(offset, maximum)};
}
// Move over the actual fragments, retaining the existing line navigation for ordinary documents.
Position PageView::move(Position position, long rows, size_t column, bool screen, const Document& document, const Layout& layout) {
    const auto current = locate(position, document, layout);
    const bool forward = rows > 0;
    const auto key = [&](const PageLine& place) { return navigation_key(place, layout); };
    const size_t wanted = screen ? static_cast<size_t>(std::max(0L, static_cast<long>(current.row) + rows)) : current.row;
    const auto* page = &at_row(wanted, document, layout);
    std::optional<PageLine> best;
    long score = std::numeric_limits<long>::max();
    while (true) {
        if (!screen) {
            index_navigation(*page, layout);
            const auto& order = page->navigation;
            auto target = order.end();
            if (page->number != current.page) {
                if (!order.empty()) target = forward ? order.begin() : std::prev(order.end());
            } else if (forward) {
                target = std::upper_bound(order.begin(), order.end(), key(current), [&](const auto& wanted, size_t index) {
                    return wanted < key(page->lines[index]);
                });
            } else {
                const auto after = std::lower_bound(order.begin(), order.end(), key(current), [&](size_t index, const auto& wanted) {
                    return key(page->lines[index]) < wanted;
                });
                if (after != order.begin()) target = std::prev(after);
            }
            if (target != order.end()) {
                // Equal visual keys choose the first source rectangle, as the scan did.
                const auto wanted = key(page->lines[*target]);
                target = std::lower_bound(order.begin(), order.end(), wanted, [&](size_t index, const auto& value) {
                    return key(page->lines[index]) < value;
                });
                return position_at(page->lines[*target], column, document, layout);
            }
        }
        if (screen) for (const auto& candidate : page->lines) {
            const auto& text = candidate.text(layout);
            if (text.blank || text.footnotes) continue;
            const long measured = std::abs(static_cast<long>(candidate.row) - static_cast<long>(wanted)) * 4096 +
                std::abs(candidate.left - current.left);
            if (measured < score) { best = candidate; score = measured; }
        }
        if (best) return position_at(*best, column, document, layout);
        if (forward && page->next < layout.line_count()) page = &at_row(page->top + static_cast<size_t>(page->height + 4), document, layout);
        else if (!forward && page->top) page = &at_row(page->top - 1, document, layout);
        else return position;
    }
}
} // namespace ep
