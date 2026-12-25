// Insert > Page Numbers: the settings of a section, and the number as it is printed.
#include "core/editor.hpp"
#include "core/formatting.hpp"
#include <algorithm>
#include <stdexcept>

namespace ep {

int page_number_value(const SectionProperties& properties, PageNumberField field) {
    switch (field) {
        case PageNumberField::Place: return !properties.auto_page_number ? 0 : properties.page_number_bottom ? 2 : 1;
        // Word stores the distance from the top of the page even for a number at the bottom.
        case PageNumberField::Distance:
            return properties.page_number_bottom ? properties.page_height - properties.page_number_top : properties.page_number_top;
        case PageNumberField::Alignment: return static_cast<int>(properties.page_number_alignment);
        case PageNumberField::Left: return properties.page_number_left;
        case PageNumberField::Style: return static_cast<int>(properties.page_number_format);
        case PageNumberField::Start: return properties.first_page_number;
        default: throw std::invalid_argument("This page number setting is not available.");
    }
}

SectionProperties page_numbers_change(const SectionProperties& properties, const PageNumberPatch& patch) {
    if (std::none_of(patch.begin(), patch.end(), [](const auto& value) { return value.has_value(); })) return properties;
    if (properties.styled)
        throw std::invalid_argument("This section is formatted by a style sheet, so its page numbers can't be changed yet.");
    const auto wanted = [&](PageNumberField field, int maximum) {
        const int value = patch[static_cast<size_t>(field)].value_or(page_number_value(properties, field));
        if (patch[static_cast<size_t>(field)] && (value < 0 || value > maximum))
            throw std::invalid_argument("A page number setting is outside the page or the available range.");
        return value;
    };
    SectionProperties result = properties;
    const int place = wanted(PageNumberField::Place, 2);
    const int distance = wanted(PageNumberField::Distance, properties.page_height);
    result.auto_page_number = place != 0;
    if (place) result.page_number_bottom = place == 2;
    result.page_number_top = static_cast<uint16_t>(result.page_number_bottom ? properties.page_height - distance : distance);
    result.page_number_alignment = static_cast<unsigned>(wanted(PageNumberField::Alignment, 3));
    result.page_number_left = static_cast<uint16_t>(wanted(PageNumberField::Left, properties.page_width));
    result.page_number_format = static_cast<unsigned>(wanted(PageNumberField::Style, 4));
    result.first_page_number = static_cast<uint16_t>(wanted(PageNumberField::Start, 65535));
    return result;
}

std::string page_number_text(size_t number, unsigned style) {
    const bool capitals = style == 1 || style == 3;
    std::string text;
    if ((style == 1 || style == 2) && number > 0 && number < 4000) {
        static const std::pair<size_t, const char*> numerals[] = {{1000, "m"}, {900, "cm"}, {500, "d"}, {400, "cd"},
            {100, "c"}, {90, "xc"}, {50, "l"}, {40, "xl"}, {10, "x"}, {9, "ix"}, {5, "v"}, {4, "iv"}, {1, "i"}};
        for (const auto& [value, letters] : numerals)
            for (; number >= value; number -= value) text += letters;
    } else if ((style == 3 || style == 4) && number > 0 && number <= 26 * 10) {
        // After z come aa, bb and so on, as word processors do.
        text.assign((number - 1) / 26 + 1, static_cast<char>('a' + (number - 1) % 26));
    } else return std::to_string(number);
    if (capitals)
        for (char& letter : text) letter = static_cast<char>(letter - 'a' + 'A');
    return text;
}

PageNumberPatch Editor::page_number_values() const {
    PageNumberPatch values;
    const auto targets = section_targets();
    for (size_t field = 0; field < values.size(); ++field)
        for (size_t target = 0; target < targets.size(); ++target) {
            const auto& ending = targets[target];
            const auto properties = ending ? document_.shown_section_format(document_[ending->paragraph][ending->offset]) :
                document_.has_section_table || document_.has_final_section ? document_.shown_final_section() : plain_section();
            const int value = page_number_value(properties, static_cast<PageNumberField>(field));
            if (!target) values[field] = value;
            else if (values[field] != value) values[field].reset();
        }
    return values;
}

SectionProperties Editor::section_at(const std::optional<Position>& ending) const {
    if (ending) return document_.section_format(document_[ending->paragraph][ending->offset]);
    return document_.has_section_table || document_.has_final_section ? document_.final_section : plain_section();
}

void Editor::format_page_numbers(const PageNumberPatch& patch) {
    const auto targets = section_targets();
    // Work out every section first, so that a value that doesn't fit leaves the document alone.
    std::vector<SectionProperties> replacements;
    bool different = false;
    for (const auto& ending : targets) {
        const auto before = section_at(ending);
        replacements.push_back(page_numbers_change(before, patch));
        different = different || replacements.back() != before;
    }
    if (!different) return;
    change("page numbers", [&] {
        for (size_t target = 0; target < targets.size(); ++target) {
            if (targets[target]) document_.replace_section_break(*targets[target], replacements[target]);
            else {
                document_.final_section = replacements[target];
                document_.has_section_table = document_.has_final_section = true;
            }
        }
        layout_.invalidate();
        relayout();
        moved();
    });
}

} // namespace ep
