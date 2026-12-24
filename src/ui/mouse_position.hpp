#pragma once
// Convert screen cells through existing wrapped lines and printed-page rectangles.
#include "core/editor.hpp"
#include "ui/view.hpp"

namespace ep::ui {
// Scroll painting and dragging use the same provisional printed-page extent.
size_t layout_scroll_rows(const Editor& editor, size_t first_row);
// Borders, empty space and page rules resolve to the nearest legal insertion point.
Position position_under_cell(const Editor& editor, const ViewGeometry& view, bool layout,
                             size_t first_row, size_t first_column, int row, int column);
}
