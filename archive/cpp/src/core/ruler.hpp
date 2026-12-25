// Tab stops on the ruler: which mark is under a ruler cell, and what an action there changes.
#pragma once

#include <optional>

#include "core/formatting.hpp"

namespace ep {

constexpr int kRulerCellTwips = 144; // The ruler has ten cells to the inch.

// The stop whose mark stands on a ruler cell. Cell 0 is the left margin.
std::optional<TabState> stop_at_cell(const FormatBytes& paragraph, int cell);
// The cell of the next stop to the right (step 1) or left (step -1), if there is one.
std::optional<int> next_stop_cell(const FormatBytes& paragraph, int cell, int step);
// What dragging from one cell to another does: a press on an empty cell makes a new left stop where
// it is let go; a stop moves along, or goes away when let go off the ruler. Empty: nothing changes.
std::optional<TabEdit> ruler_drag(const FormatBytes& paragraph, int from, int to, bool off_ruler);

} // namespace ep
