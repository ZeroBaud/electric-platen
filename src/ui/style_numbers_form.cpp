// Insert > Page Numbers.
#include "ui/screen_parts.hpp"
#include "ui/style_forms.hpp"
#include "ui/form_dialog.hpp"
#include <algorithm>
#include <stdexcept>

namespace ep {
namespace {
// In the order of PageNumberField. Alignments are listed as people read them, not as they are stored.
const std::vector<std::vector<std::string>> choices = {
    {"None", "Top of page", "Bottom of page"}, {}, {"Left margin", "Center", "Right margin", "From left edge"}, {},
    {"1, 2, 3", "I, II, III", "i, ii, iii", "A, B, C", "a, b, c"}, {"Continue"}
};
const std::array<int, 4> stored_alignment = {3, 2, 1, 0};
constexpr int continued = 65535;

std::optional<int> parse_field(size_t field, const std::string& text) {
    const auto property = static_cast<PageNumberField>(field);
    if (property == PageNumberField::Distance || property == PageNumberField::Left) return measurement_twips(text);
    if (property == PageNumberField::Start) return text == "Continue" ? continued : section_number(text, continued - 1);
    const auto found = std::find(choices[field].begin(), choices[field].end(), text);
    if (found == choices[field].end()) return {};
    const int index = static_cast<int>(found - choices[field].begin());
    return property == PageNumberField::Alignment ? stored_alignment[static_cast<size_t>(index)] : index;
}

std::string field_label(size_t field, int value) {
    const auto property = static_cast<PageNumberField>(field);
    if (property == PageNumberField::Distance || property == PageNumberField::Left) return measurement_label(value);
    if (property == PageNumberField::Start) return value == continued ? "Continue" : std::to_string(value);
    if (property == PageNumberField::Alignment)
        value = static_cast<int>(std::find(stored_alignment.begin(), stored_alignment.end(), value) - stored_alignment.begin());
    return value < static_cast<int>(choices[field].size()) ? choices[field][static_cast<size_t>(value)] : "";
}
} // namespace

// Edit only documented section fields, retaining unrelated properties.
bool style_numbers_form(const ui::Redraw& redraw, Style& style) {
    auto working=style;
    const auto properties=direct_style_section(style);
    auto updated=properties;
    PageNumberPatch common;
    for (size_t field=0;field<common.size();++field) common[field]=page_number_value(properties,static_cast<PageNumberField>(field));
    const std::array<const char*, 6> labels = {"Show at", "Distance", "Align at", "From left edge", "Style", "Start at"};
    std::vector<ui::FormField> fields;
    for (size_t field = 0; field < common.size(); ++field) {
        ui::FormField entry;
        entry.label = labels[field];
        if (field == 0) entry.heading = "Position";
        if (field == static_cast<size_t>(PageNumberField::Style)) entry.heading = "Numbers";
        entry.choices = choices[field];
        entry.editable = choices[field].size() <= 1;
        if (common[field]) entry.value = field_label(field, *common[field]);
        entry.valid = [field](const std::string& text) { return parse_field(field, text).has_value(); };
        fields.push_back(entry);
    }
    ui::FormExtras extras;
    const bool had_none = common[0] == 0;
    extras.changed = [had_none](auto& draft, size_t changed) {
        auto& alignment = draft[static_cast<size_t>(PageNumberField::Alignment)];
        // Word starts at 7.25" from the left; most people today expect a new number in the center.
        if (had_none && changed == static_cast<size_t>(PageNumberField::Place) && draft[changed].value != "None" && !alignment.changed) {
            alignment.value = "Center";
            alignment.changed = true;
        }
        // A distance from the left edge only counts with that alignment.
        if (changed == static_cast<size_t>(PageNumberField::Left)) {
            alignment.value = "From left edge";
            alignment.changed = true;
        }
    };
    extras.accept = [&](auto& draft) -> std::string {
        PageNumberPatch patch;
        for (size_t field = 0; field < draft.size(); ++field)
            if (draft[field].changed && !draft[field].value.empty()) patch[field] = parse_field(field, draft[field].value);
        try { updated=page_numbers_change(direct_style_section(working),patch); return {}; }
        catch (const std::invalid_argument& error) { return error.what(); }
    };
    const bool accepted=ui::form_dialog(redraw, "Page Numbers", fields, "The numbers show in Layout view.", extras);
    if (accepted) { working.paragraph=encode_section(updated); style=std::move(working); }
    return accepted;
}
} // namespace ep
