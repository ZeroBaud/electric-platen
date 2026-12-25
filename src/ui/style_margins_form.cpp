// Margins uses the same mixed-value form as paragraph formatting.
#include "ui/screen_parts.hpp"
#include "ui/style_forms.hpp"
#include "ui/form_dialog.hpp"
#include <algorithm>
#include <stdexcept>

namespace ep {
namespace {
// Paper sizes in whole twips; ISO A4 dimensions are rounded from 210 by 297 mm.
const std::vector<std::string> paper_names = {"Letter", "Legal", "A4", "Custom"};
const std::array<std::pair<int, int>, 3> paper_sizes = {{{12240, 15840}, {12240, 20160}, {11906, 16838}}};
// The rows of the box after Paper, in the order people think of them.
struct MarginRow { MarginField property; const char* label; const char* heading; };
const std::vector<MarginRow> rows = {
    {MarginField::Width, "Width", ""}, {MarginField::Height, "Height", ""},
    {MarginField::Top, "Top", "Margins"}, {MarginField::Bottom, "Bottom", ""},
    {MarginField::Left, "Left", ""}, {MarginField::Right, "Right", ""},
    {MarginField::Gutter, "Gutter for binding", ""}, {MarginField::Mirror, "Mirror margins", ""}};
constexpr size_t paper_row = 0, width_row = 1, height_row = 2;

// Translate only explicitly edited fields, leaving mixed or cleared controls untouched.
MarginPatch margin_patch(const std::vector<ui::FormField>& fields) {
    MarginPatch patch;
    for (size_t row = 0; row < rows.size(); ++row) {
        const auto& entry = fields[row + 1];
        if (!entry.changed || entry.value.empty()) continue;
        patch[static_cast<size_t>(rows[row].property)] = rows[row].property == MarginField::Mirror ?
            std::optional<int>(entry.value == "On") : measurement_twips(entry.value);
    }
    return patch;
}
} // namespace

// Choosing a paper fills in both dimensions; typing either one makes it Custom.
// Edit only documented section fields, retaining unrelated properties.
bool style_margins_form(const ui::Redraw& redraw, Style& style) {
    auto working=style;
    const auto properties=direct_style_section(style);
    auto updated=properties;
    MarginPatch common;
    for (size_t field=0;field<common.size();++field) common[field]=margin_value(properties,static_cast<MarginField>(field));
    std::vector<ui::FormField> fields(1);
    fields[paper_row].label = "Paper";
    fields[paper_row].heading = "Page";
    fields[paper_row].choices = paper_names;
    fields[paper_row].editable = false;
    const auto width = common[static_cast<size_t>(MarginField::Width)];
    const auto height = common[static_cast<size_t>(MarginField::Height)];
    if (width && height) {
        fields[paper_row].value = "Custom";
        for (size_t paper = 0; paper < paper_sizes.size(); ++paper)
            if (paper_sizes[paper] == std::pair{*width, *height}) fields[paper_row].value = paper_names[paper];
    }
    for (const auto& row : rows) {
        const auto& value = common[static_cast<size_t>(row.property)];
        ui::FormField entry;
        entry.label = row.label;
        entry.heading = row.heading;
        entry.check = row.property == MarginField::Mirror;
        if (entry.check) {
            entry.choices = {"Off", "On"};
            entry.editable = false;
            if (value) entry.value = *value ? "On" : "Off";
        } else {
            if (value) entry.value = measurement_label(*value);
            entry.valid = [](const std::string& text) {
                const auto distance = measurement_twips(text);
                return distance && *distance >= 0;
            };
        }
        fields.push_back(entry);
    }
    ui::FormExtras extras;
    extras.changed = [](auto& draft, size_t changed) {
        if (changed == paper_row) {
            const auto found = std::find(paper_names.begin(), paper_names.end(), draft[paper_row].value);
            const size_t paper = static_cast<size_t>(found - paper_names.begin());
            if (paper >= paper_sizes.size()) return;
            draft[width_row].value = measurement_label(paper_sizes[paper].first);
            draft[height_row].value = measurement_label(paper_sizes[paper].second);
            draft[width_row].changed = draft[height_row].changed = true;
        } else if (changed == width_row || changed == height_row) draft[paper_row].value = "Custom";
    };
    // Margins that leave no room keep the box open, so they can be corrected.
    extras.accept = [&](auto& draft) -> std::string {
        try {
            updated=margins_change(properties,margin_patch(draft));
            return {};
        } catch (const std::invalid_argument& error) { return error.what(); }
    };
    const bool accepted=ui::form_dialog(redraw, "Format Margins", fields, "", extras);
    if (accepted) { working.paragraph=encode_section(updated); style=std::move(working); }
    return accepted;
}
} // namespace ep
