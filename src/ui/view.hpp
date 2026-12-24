#pragma once
// Screen geometry is shared by painting, cursor placement and page movement.
#include <algorithm>
#include "ui/appearance.hpp"
#include "core/settings.hpp"

namespace ep::ui {

// Coordinates of optional screen furniture and the remaining text rectangle.
struct ViewGeometry {
    int ribbon_row;
    int window_top;
    int window_bottom;
    int ruler_row;
    int text_top;
    int text_left;
    int text_height;
    int text_width;
    int status_row;
    int message_row; // Also used for transient messages when the bar is hidden.
};

// Borders and scroll bars share cells; transient menus/messages overlay the text.
inline ViewGeometry view_geometry(const ViewSettings& settings, int rows, int columns, int page_columns = 0) {
    ViewGeometry geometry{};
    int next_row = settings.menu ? 1 : 0;
    geometry.ribbon_row = settings.ribbon ? next_row++ : -1;
    geometry.window_top = next_row;
    geometry.status_row = settings.status_bar ? rows - (settings.message_bar ? 2 : 1) : -1;
    geometry.message_row = rows - 1;
    geometry.window_bottom = rows - 1 - (settings.status_bar ? 1 : 0) - (settings.message_bar ? 1 : 0);
    next_row += settings.window_borders ? 1 : 0;
    geometry.ruler_row = settings.ruler ? next_row++ : -1;
    geometry.text_top = next_row;
    geometry.text_left = settings.window_borders ? 1 : 0;
    const int bottom_edge = settings.window_borders || settings.horizontal_scroll ? 1 : 0;
    const int right_edge = settings.window_borders || settings.vertical_scroll ? 1 : 0;
    geometry.text_height = std::max(1, geometry.window_bottom - next_row + 1 - bottom_edge);
    geometry.text_width = std::max(1, columns - geometry.text_left - right_edge);
    // Keep one cell after a full line for its insertion cursor.
    if (page_columns > 0) {
        const int inset = page_inset(geometry.text_width, page_columns+1);
        geometry.text_left += inset;
        geometry.text_width = std::min(geometry.text_width, page_columns+1);
    }
    return geometry;
}

}  // namespace ep::ui
