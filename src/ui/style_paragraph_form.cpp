// Format Paragraph keeps its draft separate from the document until acceptance.
#include "ui/screen_parts.hpp"
#include "ui/style_forms.hpp"
#include "ui/form_dialog.hpp"
#include "core/formatting.hpp"
#include <algorithm>
#include <stdexcept>

namespace ep {
namespace {
// How a property is shown and typed.
enum class Kind { Choice, Check, Indent, Lines, Space };
struct ParagraphControl {
    ParagraphField field; // Core property, independent of dialog order.
    const char* label; // Plain label; the reusable form assigns a shortcut.
    Kind kind;
    std::vector<std::string> choices; // For measurements, only the usual ones: others can be typed.
    const char* heading = ""; // Begins a group of fields.
};
const std::vector<ParagraphControl> controls = {
    {ParagraphField::Alignment, "Alignment", Kind::Choice, {"Left", "Center", "Right", "Justified"}},
    {ParagraphField::Left, "Left", Kind::Indent, {"0\"", "0.25\"", "0.5\"", "1\""}, "Indents"},
    {ParagraphField::Right, "Right", Kind::Indent, {"0\"", "0.25\"", "0.5\"", "1\""}},
    {ParagraphField::First, "First line", Kind::Indent, {"0\"", "0.25\"", "0.5\"", "-0.25\"", "-0.5\""}},
    {ParagraphField::Spacing, "Between lines", Kind::Lines, {"Single", "1.5 lines", "Double", "Auto"}, "Spacing"},
    {ParagraphField::Before, "Before the paragraph", Kind::Space, {"0 pt", "6 pt", "12 pt", "24 pt"}},
    {ParagraphField::After, "After the paragraph", Kind::Space, {"0 pt", "6 pt", "12 pt", "24 pt"}},
    {ParagraphField::KeepTogether, "Keep its lines on one page", Kind::Check, {}, "Page breaks"},
    {ParagraphField::KeepNext, "Keep on the page of the next paragraph", Kind::Check, {}},
};
constexpr int auto_spacing = -80; // Word's mark for spacing that follows the font.
constexpr int one_line = 240; // Twips.

// A value as the box shows it.
std::string shown_value(const ParagraphControl& control, int value) {
    switch (control.kind) {
        case Kind::Choice: return control.choices[static_cast<size_t>(value)];
        case Kind::Check: return value ? "On" : "Off";
        case Kind::Indent: return measurement_label(value);
        case Kind::Space: return distance_in_points(value);
        case Kind::Lines: break;
    }
    if (value == auto_spacing) return "Auto";
    if (value == one_line) return "Single";
    if (value == one_line * 3 / 2) return "1.5 lines";
    if (value == one_line * 2) return "Double";
    return distance_in_points(value);
}
// What was typed or picked, as a property value. Nothing if it can't be one.
std::optional<int> control_value(const ParagraphControl& control, const std::string& text) {
    if (control.kind == Kind::Check) return text == "On";
    for (size_t choice = 0; control.kind == Kind::Choice && choice < control.choices.size(); ++choice)
        if (control.choices[choice] == text) return static_cast<int>(choice);
    if (control.kind == Kind::Choice) return {};
    if (control.kind == Kind::Lines)
        for (int named : {auto_spacing, one_line, one_line * 2}) if (shown_value(control, named) == text) return named;
    const auto twips = measurement_twips(text, control.kind == Kind::Indent ? "in" : control.kind == Kind::Lines ? "li" : "pt");
    return twips && paragraph_value_valid(control.field, *twips) ? twips : std::nullopt;
}
} // namespace

// Every changed field is submitted together, making OK a single Undo step.
// Nested formatting edits share one local definition, with one final sheet commit.
bool style_paragraph_form(const ui::Redraw& redraw, Style& style) {
    direct_style_paragraph(style);
    auto working=style;
    ParagraphPatch common;
    for (size_t field=0;field<common.size();++field) common[field]=paragraph_value(style.paragraph,static_cast<ParagraphField>(field));
    std::vector<ui::FormField> fields;
    for (const auto& control : controls) {
        const auto value = common[static_cast<size_t>(control.field)];
        fields.push_back({control.label, value ? shown_value(control, *value) : "", control.choices,
            [control](const std::string& typed) { return control_value(control, typed).has_value(); },
            control.kind != Kind::Choice, control.heading, control.kind == Kind::Check});
    }
    ui::FormExtras extras;
    extras.buttons={
        {"&Tabs",[&](auto&) { style_tabs_form(redraw,working); return std::string{}; }},
        {"&Borders",[&](auto&) { style_borders_form(redraw,working); return std::string{}; }},
        {"&More",[&](auto&) -> std::string {
            try {
                const int choice=ui::ask(redraw,"Paragraph Style",{"Additional paragraph properties"},{"&Running","&Position","Cancel"});
                if (choice==0) style_running_form(redraw,working);
                if (choice==1) style_position_form(redraw,working);
                return {};
            } catch (const std::exception& error) { return error.what(); }
        }}
    };
    if (!ui::form_dialog(redraw,"Style Paragraph",fields,"Sizes accept inches, cm and pt.",extras)) return false;
    ParagraphPatch patch;
    for (size_t field = 0; field < fields.size(); ++field)
        if (fields[field].changed && !fields[field].value.empty())
            patch[static_cast<size_t>(controls[field].field)] = control_value(controls[field], fields[field].value);
    try {
        for (size_t field=0;field<patch.size();++field)
            if (patch[field]) working.paragraph=paragraph_change(working.paragraph,static_cast<ParagraphField>(field),*patch[field]);
        style=std::move(working); return true;
    } catch (const std::invalid_argument& error) {
        ui::ask(redraw, "Style Paragraph", message_lines(error.what()), {"OK"});
        return false;
    }
}
} // namespace ep
