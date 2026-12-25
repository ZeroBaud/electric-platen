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
    int window_left, window_width; // Everything between the borders, wider than a centred page.
    int message_row; // Also used for transient messages when the bar is hidden.
};

// `left_room` and `right_room` are the cells of paper outside the page's columns, so the whole sheet is centred.
// Borders and scroll bars share cells; transient menus/messages overlay the text.
inline ViewGeometry view_geometry(const ViewSettings& settings, int rows, int columns, int page_columns = 0,
                                  int left_room = 0, int right_room = 0, int overflow = 0) {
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
    geometry.window_left = geometry.text_left;
    geometry.window_width = geometry.text_width;
    // Keep one cell after a full line for its insertion cursor.
    if (page_columns > 0) {
        int inset = page_inset(geometry.text_width, page_columns+1);
        if (left_room || right_room) // Where the sheet doesn't fit, each margin loses about the same.
            inset = std::clamp((geometry.text_width - page_columns - left_room - right_room) / 2 + left_room,
                               0, std::max(0, geometry.text_width - page_columns - 1));
        geometry.text_left += inset;
        // Lines longer than the page run into the margin; the page moves aside only if they need its room.
        if (overflow > 0) {
            const int longer = std::max(0, geometry.text_width - page_columns - 1 - overflow);
            geometry.text_left -= std::max(0, inset - longer);
            inset = std::min(inset, longer);
        }
        geometry.text_width = std::min(geometry.text_width - (overflow > 0 ? inset : 0), page_columns+1+overflow);
    }
    return geometry;
}

}  // namespace ep::ui
