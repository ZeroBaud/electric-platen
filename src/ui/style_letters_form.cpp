// Character definition editing stages on a caller-owned Style copy.
#include "ui/screen_parts.hpp"
#include "ui/style_forms.hpp"
#include <algorithm>
namespace ep {
// Character rows use the same font, size and exclusive-capitals controls as Format Character.
bool style_letters_form(const ui::Redraw& redraw, Style& style, const PrinterDescription& printer) {
    if (!style.characters.empty() && (static_cast<unsigned char>(style.characters.front())&1))
        throw std::invalid_argument("The definition's character properties cannot be resolved for editing.");
    using Field = CharacterField;
    struct LabelledField { Field field; const char* label; };
    const std::vector<LabelledField> fields = {
        {Field::Bold, "Bold"}, {Field::Italic, "Italic"}, {Field::Underline, "Underline"},
        {Field::DoubleUnderline, "Double underline"}, {Field::Strike, "Strikethrough"},
        {Field::SmallCapitals, "Small capitals"}, {Field::Capitals, "All capitals"}, {Field::Hidden, "Hidden"},
        {Field::Baseline, "Position"}, {Field::Font, "Font"}, {Field::Size, "Size"},
    };
    const FormatBytes format = style.characters;
    auto index_of = [](const std::vector<int>& values, int wanted) {
        return static_cast<int>(std::find(values.begin(), values.end(), wanted) - values.begin());
    };

    // What the font and position options stand for, in the order shown. If the
    // text has a font or position not on the list, it is added at the end, so
    // that opening the dialog never loses it.
    const int current_font = character_value(format, Field::Font);
    std::vector<int> font_codes;
    for (const auto& font : printer.fonts) font_codes.push_back(font.code);
    if (std::find(font_codes.begin(), font_codes.end(), current_font) == font_codes.end())
        font_codes.push_back(current_font);

    const int current_baseline = character_value(format, Field::Baseline);
    std::vector<int> baselines = {0, 6, -6};   // half points
    const bool custom_baseline = std::find(baselines.begin(), baselines.end(), current_baseline) == baselines.end();
    if (custom_baseline) baselines.push_back(current_baseline);

    std::vector<ui::ChoiceRow> rows;
    for (const auto& [field, label] : fields) {
        ui::ChoiceRow row{label, {"Off", "On"}, character_value(format, field)};
        if (field == Field::Capitals || field == Field::SmallCapitals) {
            row.exclusive_group = 1;   // only one kind of capitals at a time
        } else if (field == Field::Baseline) {
            row.options = {"Normal", "Superscript (+3 pt)", "Subscript (-3 pt)"};
            if (custom_baseline) row.options.push_back("Custom " + std::to_string(current_baseline) + " half points");
            row.chosen = index_of(baselines, current_baseline);
        } else if (field == Field::Font) {
            row.options.clear();
            for (int font_code : font_codes)
                row.options.push_back(font_label(printer, character_change(format, Field::Font, font_code)));
            row.chosen = index_of(font_codes, current_font);
            row.drops_list = true;
        } else if (field == Field::Size) {
            // Option 0 is 1 half point, option 1 is 2, and so on.
            row.options.clear();
            for (int half_points = 1; half_points <= 255; ++half_points)
                row.options.push_back(size_label(character_change(format, Field::Size, half_points)));
            row.chosen = std::clamp(character_value(format, Field::Size) - 1, 0, 254);
            row.drops_list = true;
            for (int half_points : size_choices(row.chosen + 1)) row.listed.push_back(half_points - 1);
            row.typed_option = [](const std::string& typed) -> std::optional<int> {
                const auto half_points = half_points_from(typed);
                return half_points ? std::optional<int>(*half_points - 1) : std::nullopt;
            };
        }
        rows.push_back(std::move(row));
    }
    if (!ui::choice_dialog(redraw, "Style Characters", rows)) return false;

    // Apply only what was changed, so a selection of mixed text keeps the rest.
    for (size_t row_index = 0; row_index < rows.size(); ++row_index) {
        if (!rows[row_index].changed) continue;
        const Field field = fields[row_index].field;
        int new_value = rows[row_index].chosen;
        if (field == Field::Font) new_value = font_codes[static_cast<size_t>(new_value)];
        if (field == Field::Baseline) new_value = baselines[static_cast<size_t>(new_value)];
        if (field == Field::Size) new_value += 1;
        style.characters=character_change(style.characters,field,new_value);
    }
    return true;
}
} // namespace ep
