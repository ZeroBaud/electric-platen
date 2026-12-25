// Borders shares the common form and submits only changed fields in a single patch.
#include "ui/screen_parts.hpp"
#include "ui/style_forms.hpp"
#include "ui/form_dialog.hpp"
#include <algorithm>
#include <stdexcept>

namespace ep {
namespace {
// In the order of BorderField; the colors are those of MS 1989 CHP clr, also used by PAP.
const std::vector<std::vector<std::string>> choices = {
    {"None","Box","Some sides"},{"Single","Bold","Double","Thick"},
    {"Off","On"},{"Off","On"},{"Off","On"},{"Off","On"},{"0%","10%","25%","50%","75%","100%"},
    {"Black","Red","Green","Blue","Violet","Magenta","Yellow","White"},
    {"Black","Red","Green","Blue","Violet","Magenta","Yellow","White"}
};
// Accept an integer percentage, with an optional trailing percent sign.
std::optional<int> shading_percent(std::string text) {
    if (!text.empty() && text.back()=='%') text.pop_back();
    if (text.empty() || text.size()>3) return {};
    int value=0;
    for (char digit:text) { if (digit<'0' || digit>'9') return {}; value=value*10+digit-'0'; }
    return value<=100 ? std::optional<int>(value) : std::nullopt;
}
} // namespace

// A field left empty differs between the paragraphs and stays as it is.
// Stage borders through the same property-mask editor.
bool style_borders_form(const ui::Redraw& redraw, Style& style) {
    direct_style_paragraph(style);
    BorderPatch common;
    for (size_t field=0;field<common.size();++field) common[field]=border_value(style.paragraph,static_cast<BorderField>(field));
    // The box lists the fields in its own order, in groups; `property` says which each one is.
    struct Row { BorderField property; const char* label; const char* heading; };
    static const std::vector<Row> rows = {
        {BorderField::Type, "Border", "Lines"}, {BorderField::Style, "Line style", ""}, {BorderField::BorderColor, "Line color", ""},
        {BorderField::Above, "Above", "Sides"}, {BorderField::Below, "Below", ""}, {BorderField::Left, "Left", ""}, {BorderField::Right, "Right", ""},
        {BorderField::Shading, "Amount", "Shading"}, {BorderField::ShadingColor, "Shading color", ""}};
    constexpr size_t shape_row = 0, first_side = 3, last_side = 6;
    const auto choices_of = [](BorderField property) -> const std::vector<std::string>& { return choices[static_cast<size_t>(property)]; };
    std::vector<ui::FormField> fields;
    for (const auto& row : rows) {
        const auto& value = common[static_cast<size_t>(row.property)];
        const auto& names = choices_of(row.property);
        const bool shading = row.property == BorderField::Shading;
        ui::FormField field;
        field.label = row.label;
        field.heading = row.heading;
        field.choices = names;
        field.editable = shading;
        field.check = fields.size() >= first_side && fields.size() <= last_side;
        if (value && shading) field.value = std::to_string(*value) + "%";
        else if (value && *value < static_cast<int>(names.size())) field.value = names[static_cast<size_t>(*value)];
        if (shading) field.valid = [](const std::string& text) { return shading_percent(text).has_value(); };
        fields.push_back(field);
    }
    ui::FormExtras extras;
    // Choosing a shape sets the sides; changing a side afterwards makes it "Some sides".
    extras.changed = [](auto& fields, size_t changed) {
        auto& shape = fields[shape_row];
        const bool fixed = shape.value == "None" || shape.value == "Box";
        if (changed == shape_row && fixed) {
            for (size_t side = first_side; side <= last_side; ++side) {
                fields[side].value = shape.value == "Box" ? "On" : "Off";
                fields[side].changed = false;
            }
        } else if (changed >= first_side && changed <= last_side) {
            shape.value = "Some sides";
            shape.changed = true;
            if (fixed) for (size_t side = first_side; side <= last_side; ++side) fields[side].changed = !fields[side].value.empty();
        }
    };
    if (!ui::form_dialog(redraw, "Style Borders", fields, "", extras)) return false;
    BorderPatch patch;
    for (size_t row = 0; row < rows.size(); ++row) {
        const auto& value = fields[row].value;
        if (!fields[row].changed || value.empty()) continue;
        const auto& names = choices_of(rows[row].property);
        patch[static_cast<size_t>(rows[row].property)] = rows[row].property == BorderField::Shading ? *shading_percent(value) :
            static_cast<int>(std::find(names.begin(), names.end(), value) - names.begin());
    }
    try { style.paragraph=borders_change(style.paragraph,patch); return true; }
    catch (const std::invalid_argument& error) { ui::ask(redraw, "Style Borders", message_lines(error.what()), {"OK"}); return false; }
}
} // namespace ep
