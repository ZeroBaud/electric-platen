// Section settings use the same keyboard, mouse and mixed-field rules as Margins.
#include "ui/screen_parts.hpp"
#include "ui/style_forms.hpp"
#include "ui/form_dialog.hpp"
#include <algorithm>
#include <stdexcept>

namespace ep {
namespace {
// Row order follows the typist's task; enum values keep documented storage identities separate.
const std::vector<std::vector<std::string>> choices = {
    {"Same page", "New column", "New page", "Odd page", "Even page"}, {}, {},
    {"Continue"}, {"1, 2, 3", "I, II, III", "i, ii, iii", "A, B, C", "a, b, c"},
    {"Off", "On"}, {"Each page", "Each section", "Continue"}, {}, {},
    {"Foot of page", "End of section"}
};
// Parse numeric controls independently of their displayed preset labels.
std::optional<int> parse_field(size_t field, const std::string& text) {
    const auto property = static_cast<SectionField>(field);
    if (property == SectionField::Gap || property == SectionField::LineDistance) return measurement_twips(text);
    if (property == SectionField::PageStart && text == "Continue") return 65535;
    if (choices[field].size() > 1) {
        const auto found = std::find(choices[field].begin(), choices[field].end(), text);
        if (found == choices[field].end()) return {};
        return static_cast<int>(found - choices[field].begin());
    }
    return section_number(text, property == SectionField::Columns ? 16 :
        property == SectionField::LineInterval ? 255 : 65534);
}
} // namespace

// Accept validates the entire selection before the single history step is recorded.
// Edit only documented section fields, retaining unrelated properties.
bool style_section_form(const ui::Redraw& redraw, Style& style) {
    auto working=style;
    const auto properties=direct_style_section(style);
    auto updated=properties;
    SectionPatch common;
    for (size_t field=0;field<common.size();++field) common[field]=section_value(properties,static_cast<SectionField>(field));
    const std::array<const char*, 10> labels = {"Start section", "Columns", "Space between", "Start at",
        "Number style", "Number lines", "Restart", "Count by", "Distance from text", "Place notes at"};
    std::vector<ui::FormField> fields;
    for (size_t field = 0; field < common.size(); ++field) {
        ui::FormField entry;
        entry.label = labels[field];
        if (field == 0) entry.heading = "Section";
        if (field == 3) entry.heading = "Page numbers";
        if (field == 5) entry.heading = "Line numbers";
        if (field == 9) entry.heading = "Footnotes";
        entry.choices = choices[field];
        entry.check = field == static_cast<size_t>(SectionField::LineNumbers);
        entry.editable = choices[field].size() <= 1;
        if (common[field]) {
            const int value = *common[field];
            if (field == 2 || field == 8) entry.value = measurement_label(value);
            else if (field == 3 && value == 65535) entry.value = "Continue";
            else if (choices[field].size() > 1) {
                if (value < static_cast<int>(choices[field].size())) entry.value = choices[field][static_cast<size_t>(value)];
            } else entry.value = std::to_string(value);
        }
        entry.valid = [field](const std::string& text) {
            const auto value = parse_field(field, text);
            return value && *value >= (field == 1 ? 1 : 0);
        };
        fields.push_back(entry);
    }
    ui::FormExtras extras;
    extras.buttons={
        {"&Page",[&](auto&) { style_margins_form(redraw,working); return std::string{}; }},
        {"&Running",[&](auto&) { style_running_positions_form(redraw,working); return std::string{}; }},
        {"Page &numbers",[&](auto&) { style_numbers_form(redraw,working); return std::string{}; }}
    };
    // Columns that touch can't be read, and counting lines by nothing means nothing: suggest what people usually want.
    extras.changed = [](auto& draft, size_t changed) {
        const auto suggest = [&](SectionField field, const std::string& value) {
            auto& entry = draft[static_cast<size_t>(field)];
            entry.value = value;
            entry.changed = true;
        };
        constexpr int half_inch = 720;
        const auto& gap = draft[static_cast<size_t>(SectionField::Gap)].value;
        const auto& interval = draft[static_cast<size_t>(SectionField::LineInterval)].value;
        if (changed == static_cast<size_t>(SectionField::Columns) &&
            section_number(draft[changed].value, 16).value_or(1) > 1 && measurement_twips(gap) == 0)
            suggest(SectionField::Gap, measurement_label(half_inch));
        if (changed == static_cast<size_t>(SectionField::LineNumbers) && draft[changed].value == "On" && interval == "0")
            suggest(SectionField::LineInterval, "1");
    };
    extras.accept = [&](auto& draft) -> std::string {
        SectionPatch patch;
        for (size_t field = 0; field < draft.size(); ++field)
            if (draft[field].changed && !draft[field].value.empty()) patch[field] = parse_field(field, draft[field].value);
        try { updated=section_change(direct_style_section(working),patch); return {}; }
        catch (const std::invalid_argument& error) { return error.what(); }
    };
    const bool accepted=ui::form_dialog(redraw, "Format Section", fields, "", extras);
    if (accepted) { working.paragraph=encode_section(updated); style=std::move(working); }
    return accepted;
}
} // namespace ep
