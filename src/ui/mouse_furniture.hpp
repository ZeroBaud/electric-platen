#pragma once
// Furniture bounds are shared by the painter and pointer dispatch.
#include "ui/mouse.hpp"
#include <array>
#include <algorithm>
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

namespace ep::ui {
// Left, center, right and justified stand together, just before the attribute buttons.
inline std::array<MouseRect, 4> alignment_buttons(int row, int columns) {
    const int left = columns - 28;
    return {{{row, left, 1, 3}, {row, left + 3, 1, 3}, {row, left + 6, 1, 3}, {row, left + 9, 1, 3}}};
}
// Whether they fit after the size field.
inline bool alignment_fits(int font_width, int columns) { return columns - 28 >= font_width + 30; }
// The paragraph's style, with its label, has a fixed place in the status bar: the numbers before it
// change with every key. The printer's name follows it.
inline MouseRect status_style_area(int row, int columns) {
    return {row, 44, 1, row < 0 || columns < 78 ? 0 : columns < 100 ? 22 : 30};
}
// The box itself, from which the list drops.
inline MouseRect status_style_box(const MouseRect& area) { return {area.top, area.left + 6, 1, area.width - 6}; }
}
