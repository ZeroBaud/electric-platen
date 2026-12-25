#include "core/ruler.hpp"

namespace ep {

// The same rounding as the marks in ruler_text.
static int cell_of(int twips) { return (twips + kRulerCellTwips / 2) / kRulerCellTwips; }

std::optional<TabState> stop_at_cell(const FormatBytes& paragraph, int cell) {
    // Of several stops on one cell the last is the one whose mark shows.
    std::optional<TabState> found;
    for (const auto& stop : tab_states({paragraph}))
        if (cell_of(stop.position) == cell) found = stop;
    return found;
}

std::optional<int> next_stop_cell(const FormatBytes& paragraph, int cell, int step) {
    std::optional<int> nearest;
    for (const auto& stop : tab_states({paragraph})) {
        const int candidate = cell_of(stop.position);
        if ((candidate - cell) * step > 0 && (!nearest || (*nearest - candidate) * step > 0)) nearest = candidate;
    }
    return nearest;
}

std::optional<TabEdit> ruler_drag(const FormatBytes& paragraph, int from, int to, bool off_ruler) {
    const auto grabbed = stop_at_cell(paragraph, from);
    if (off_ruler) {
        if (!grabbed) return {};
        return TabEdit{TabEdit::Clear, grabbed->position, {}, {}, {}};
    }
    // Letting go on another stop would lose one of them.
    if (to <= 0 || (grabbed && from == to) || stop_at_cell(paragraph, to)) return {};
    TabEdit edit{TabEdit::Set, to * kRulerCellTwips, {}, {}, {}};
    if (grabbed) edit.previous_position = grabbed->position;
    else edit.kind = 0; // A left stop
    return edit;
}

} // namespace ep
