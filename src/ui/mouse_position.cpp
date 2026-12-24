#include "ui/mouse_position.hpp"
#include <algorithm>
#include <limits>

namespace ep::ui {
size_t layout_scroll_rows(const Editor& editor, size_t first_row) {
    const auto& page = editor.page_view().at_row(first_row,editor.document(),editor.layout());
    return std::max(page.top+static_cast<size_t>(page.height+4),
        editor.page_view().known_pages()*static_cast<size_t>(page.height+4));
}
Position position_under_cell(const Editor& editor, const ViewGeometry& view, bool printed,
                             size_t first_row, size_t first_column, int row, int column) {
    const auto& layout = editor.layout();
    const size_t row_offset = static_cast<size_t>(std::max<int64_t>(0,static_cast<int64_t>(row)-view.text_top));
    const size_t document_row = first_row+std::min(row_offset,std::numeric_limits<size_t>::max()-first_row);
    const int document_column = static_cast<int>(std::clamp<int64_t>(
        static_cast<int64_t>(std::min(first_column,static_cast<size_t>(std::numeric_limits<int>::max())))+
        static_cast<int64_t>(column)-view.text_left,0,std::numeric_limits<int>::max()));
    if (!printed) return layout.position_at(layout.line_at_row(document_row),
        static_cast<size_t>(std::max(0, document_column)));
    const auto& page = editor.page_view().at_row(document_row, editor.document(), layout);
    const PageLine* nearest = nullptr;
    uint64_t distance = std::numeric_limits<uint64_t>::max();
    std::vector<PageLine> visible;
    for (const auto& place : page.lines)
        if (!layout.line(place.line).running || layout.line(place.line).break_rule) visible.push_back(place);
    visible.insert(visible.end(), page.running.begin(), page.running.end());
    for (const auto& place : visible) {
        // Prefer the column under the pointer before choosing its nearest text row.
        const int horizontal = document_column < place.left ? place.left - document_column :
            std::max(0, document_column - place.left - place.width);
        const size_t vertical = document_row > place.row ? document_row - place.row : place.row - document_row;
        const uint64_t candidate = static_cast<uint64_t>(horizontal) * 1000000 + vertical;
        if (candidate < distance) { nearest = &place; distance = candidate; }
    }
    if (!nearest) return editor.cursor();
    return editor.page_view().position_at(*nearest,
        static_cast<size_t>(std::max(0, document_column - nearest->left)), editor.document(), layout);
}
}
