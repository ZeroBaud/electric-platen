// Position choices are the values in MS 1989 Appendix PAP, with Inside and Outside as Word 5.5 writes them.
#include "ui/screen_parts.hpp"
#include "ui/style_forms.hpp"
#include "ui/form_dialog.hpp"
#include <algorithm>
#include <stdexcept>
namespace ep {
namespace {
const std::vector<std::vector<std::pair<std::string, int>>> choices = {
    {{"Left",-80},{"Center",-81},{"Right",-82},{"Inside",-83},{"Outside",-84}},
    {{"Column",0},{"Margins",1},{"Page",2}},
    {{"In line",-70},{"Top",-71},{"Center",-72},{"Bottom",-73}},
    {{"Margins",0},{"Page",1}},
    {{"One column",-90},{"Two columns",-91},{"Between margins",-92},{"Picture width",-93}}, {}
};
std::optional<int> value(size_t field, const std::string& text) {
    for (const auto& choice : choices[field]) if (choice.first == text) return choice.second;
    if (field == 1 || field == 3) return {};
    const auto measured = measurement_twips(text);
    return measured && position_value_valid(static_cast<PositionField>(field), *measured) ? measured : std::nullopt;
}
std::string label(size_t field, int number) {
    for (const auto& choice : choices[field]) if (choice.second == number) return choice.first;
    return measurement_label(number);
}
}
// Position stays a staged paragraph property until the manager accepts.
bool style_position_form(const ui::Redraw& redraw, Style& style) {
    direct_style_paragraph(style);
    if (header_value(style.paragraph,HeaderField::Kind)) throw std::invalid_argument("Make the style Body text before positioning it.");
    auto updated=style.paragraph;
    PositionPatch common;
    for (size_t field=0;field<common.size();++field) common[field]=position_value(style.paragraph,static_cast<PositionField>(field));
    const std::array<const char*,6> labels = {"Horizontal place", "Measured from", "Vertical place", "Measured from", "Paragraph width", "Distance from text"};
    std::vector<ui::FormField> fields;
    for (size_t field = 0; field < common.size(); ++field) {
        ui::FormField entry;
        entry.label = labels[field];
        if (field == 0) entry.heading = "Horizontal";
        if (field == 2) entry.heading = "Vertical";
        if (common[field]) entry.value = label(field, *common[field]);
        for (const auto& choice : choices[field]) entry.choices.push_back(choice.first);
        entry.editable = field != 1 && field != 3;
        entry.valid = [field](const std::string& typed) { return value(field, typed).has_value(); };
        fields.push_back(std::move(entry));
    }
    ui::FormExtras extras;
    extras.accept = [&](auto& draft) -> std::string {
        PositionPatch patch;
        for (size_t field = 0; field < draft.size(); ++field)
            if (draft[field].changed && !draft[field].value.empty()) patch[field] = value(field, draft[field].value);
        try { updated=position_change(style.paragraph,patch); return {}; }
        catch (const std::invalid_argument& error) { return error.what(); }
    };
    const bool accepted=ui::form_dialog(redraw, "Style Position", fields,
        "Type inches, cm or pt. In line: with the text.", extras);
    if (accepted) style.paragraph=std::move(updated);
    return accepted;
}
} // namespace ep
