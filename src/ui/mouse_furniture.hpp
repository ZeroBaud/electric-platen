#pragma once
// Furniture bounds are shared by the painter and pointer dispatch.
#include "ui/mouse.hpp"
#include <array>
namespace ep::ui {
// The close mark occupies three cells at the title strip's right end.
inline MouseRect close_area(int row, int columns) { return {row, columns - 4, 1, 3}; }
// Bold, italic and underline occupy the same fixed right-hand slots in either view.
inline std::array<MouseRect, 3> ribbon_buttons(int row, int columns) {
    return {{{row, columns - 14, 1, 3}, {row, columns - 10, 1, 3}, {row, columns - 6, 1, 3}}};
}
}

namespace ep::ui {
// Font and size bounds include their labels, but none of the blank ribbon.
inline std::array<MouseRect,2> ribbon_fields(int row,int font_width) {
    return {{{row,2,1,font_width+7},{row,12+font_width,1,17}}};
}
// The boxes that show the font and size, without their labels. Their lists drop from these.
inline std::array<MouseRect,2> ribbon_boxes(int row,int font_width) {
    return {{{row,8,1,font_width+1},{row,18+font_width,1,11}}};
}
}

namespace ep::ui {
// Horizontal arrows and their track span the bottom border, independent of page centering.
inline MouseRect horizontal_bar_area(int row,int columns) { return {row,1,1,columns-2}; }
// The vertical bar shares the document's right border and its visible text rows.
inline MouseRect vertical_bar_area(int top,int height,int columns) { return {top,columns-1,height,1}; }
}
