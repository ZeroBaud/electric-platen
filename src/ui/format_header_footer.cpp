// Running paragraphs share the measurement, mixed-field and input rules of other forms.
#include "ui/screen_parts.hpp"
#include "ui/form_dialog.hpp"
#include <algorithm>
#include <stdexcept>

namespace ep {
namespace {
// Keep choice identities separate from labels shown to the typist.
const std::vector<std::vector<std::string>> choices = {
    {"Body text", "Header", "Footer"}, {"Off", "On"}, {"Off", "On"}, {"Off", "On"}, {},
    {"Left margin", "Edge of paper"}
};
// Inches, cm and points all pass through the existing integer measurement parser.
std::optional<int> parse_header(size_t field, const std::string& text) {
    if (field == 4) return measurement_twips(text);
    const auto found = std::find(choices[field].begin(), choices[field].end(), text);
    if (found == choices[field].end()) return {};
    return static_cast<int>(found - choices[field].begin());
}
} // namespace

// Stage paragraph flags and section distance together, then validate before changing anything.
void Screen::header_footer_dialog() {
    const auto common = editor_.header_footer_values();
    const std::array<const char*, 6> labels = {"Paragraph", "First page", "Odd pages", "Even pages", "Distance from edge", "Align at"};
    std::vector<ui::FormField> fields;
    for (size_t field = 0; field < common.size(); ++field) {
        ui::FormField entry;
        entry.label = labels[field];
        entry.choices = choices[field];
        entry.editable = field == 4;
        entry.check = field > 0 && field < 4;
        if (common[field]) entry.value = field == 4 ? measurement_label(*common[field]) : choices[field][static_cast<size_t>(*common[field])];
        entry.valid = [field](const std::string& text) {
            const auto value = parse_header(field, text);
            return value && *value >= 0 && *value <= 65535;
        };
        fields.push_back(entry);
    }
    ui::FormExtras extras;
    // A new running paragraph starts on all pages; existing page choices remain independent.
    extras.changed = [this](auto& draft, size_t field) {
        if (field != 0) return;
        // Show the distance that goes with the choice, until the typist sets one.
        const bool body = draft[0].value == "Body text";
        if (!draft[4].changed) draft[4].value = body ? "" : measurement_label(editor_.header_distance(draft[0].value == "Footer"));
        if (body) return;
        if (draft[1].value == "Off" && draft[2].value == "Off" && draft[3].value == "Off")
            for (size_t page = 1; page < 4; ++page) { draft[page].value = "On"; draft[page].changed = true; }
    };
    extras.accept = [&](auto& draft) -> std::string {
        HeaderPatch patch;
        for (size_t field = 0; field < draft.size(); ++field)
            if (draft[field].changed && !draft[field].value.empty()) patch[field] = parse_header(field, draft[field].value);
        try { editor_.format_header_footer(patch); return {}; }
        catch (const std::invalid_argument& error) { return error.what(); }
    };
    ui::form_dialog(redraw(), "Format Header/Footer", fields,
        "Header: from top edge. Footer: from bottom edge.", extras);
}
} // namespace ep
