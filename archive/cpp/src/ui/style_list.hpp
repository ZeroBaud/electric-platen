#pragma once
// A described style list shared by Apply and Define; data stays outside the screen layer.
#include "ui/tui.hpp"
#include "core/style_sheet.hpp"
namespace ep::ui {
// Arrow keys select, Enter accepts, Esc cancels, and a style key selects its row.
std::optional<int> style_list(const Redraw& redraw, const std::string& title, const StyleSheet& sheet, int code);
}
