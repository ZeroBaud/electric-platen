// Section geometry operations, shared by Margins and the forthcoming Section box.
#include "core/formatting.hpp"
#include "core/editor.hpp"
#include <algorithm>
#include <stdexcept>

namespace ep {
// MS 1989 Appendix SEP (bytes 2-24): text width is per column, not per page.
int margin_value(const SectionProperties& properties, MarginField field) {
    const int columns = static_cast<int>(properties.columns);
    switch (field) {
        case MarginField::Top: return properties.top_margin;
        case MarginField::Bottom: return properties.page_height - properties.top_margin - properties.text_height;
        case MarginField::Left: return properties.left_margin;
        case MarginField::Right: return properties.page_width - properties.left_margin - properties.gutter -
            columns * properties.column_width - std::max(0, columns - 1) * properties.column_spacing;
        case MarginField::Gutter: return properties.gutter;
        case MarginField::Mirror: return properties.mirror_margins;
        case MarginField::Width: return properties.page_width;
        case MarginField::Height: return properties.page_height;
        default: throw std::invalid_argument("Unknown margin field");
    }
}

// Geometry is calculated in whole twips. Columns are equally wide, so up to a twip each can go to
// the right margin; nobody can see 1/1440 inch, and refusing the margin would only puzzle people.
SectionProperties margins_change(const SectionProperties& properties, const MarginPatch& patch) {
    if (std::none_of(patch.begin(), patch.end(), [](const auto& value) { return value.has_value(); })) return properties;
    if (properties.styled) throw std::invalid_argument("This section is formatted by a style sheet, so its margins can't be changed yet.");
    std::array<int, static_cast<size_t>(MarginField::Count)> values{};
    for (size_t field = 0; field < values.size(); ++field) {
        values[field] = patch[field].value_or(margin_value(properties, static_cast<MarginField>(field)));
        if (patch[field] && (*patch[field] < 0 || *patch[field] > (field == static_cast<size_t>(MarginField::Mirror) ? 1 : 65535)))
            throw std::invalid_argument("A margin or page size is too large.");
    }
    const auto get = [&](MarginField field) { return values[static_cast<size_t>(field)]; };
    const auto changed = [&](MarginField field) {
        const auto index = static_cast<size_t>(field);
        return patch[index] && *patch[index] != margin_value(properties, field);
    };
    SectionProperties result = properties;
    result.mirror_margins = get(MarginField::Mirror) != 0;
    if (changed(MarginField::Top) || changed(MarginField::Bottom) || changed(MarginField::Height)) {
        const int height = get(MarginField::Height) - get(MarginField::Top) - get(MarginField::Bottom);
        if (height < 240 || height > 65535) throw std::invalid_argument("These margins leave no room for text between top and bottom.");
        result.page_height = static_cast<uint16_t>(get(MarginField::Height));
        result.top_margin = static_cast<uint16_t>(get(MarginField::Top));
        result.text_height = static_cast<uint16_t>(height);
    }
    if (changed(MarginField::Left) || changed(MarginField::Right) || changed(MarginField::Gutter) ||
        changed(MarginField::Width)) {
        const int columns = static_cast<int>(properties.columns);
        if (columns < 1 || columns > 16) throw std::invalid_argument("This section has more columns than can be changed here.");
        const int width = get(MarginField::Width) - get(MarginField::Left) - get(MarginField::Right) -
            get(MarginField::Gutter) - (columns - 1) * properties.column_spacing;
        if (width < columns * 144)
            throw std::invalid_argument("These margins leave no room for text between left and right.");
        result.page_width = static_cast<uint16_t>(get(MarginField::Width));
        result.left_margin = static_cast<uint16_t>(get(MarginField::Left));
        result.gutter = static_cast<uint16_t>(get(MarginField::Gutter));
        result.column_width = static_cast<uint16_t>(width / columns);
    }
    return result;
}

// Only opening or accepting a section dialog walks section boundaries; typing never calls this.
std::vector<std::optional<Position>> Editor::section_targets() const {
    const auto range = selection().value_or(std::pair{cursor_, cursor_});
    std::vector<std::optional<Position>> targets;
    Position place = range.first;
    while (true) {
        const auto ending = document_.section_break_from(place);
        targets.push_back(ending);
        if (!ending || *ending >= range.second) break;
        place = *ending;
        ++place.offset;
    }
    return targets;
}

// Each field is common only when every touched section agrees on its effective measurement.
MarginPatch Editor::margin_values() const {
    MarginPatch values;
    const auto targets = section_targets();
    for (size_t field = 0; field < values.size(); ++field) {
        bool first = true;
        for (const auto& ending : targets) {
            const auto properties = ending ? document_.section_format(document_[ending->paragraph][ending->offset]) :
                document_.has_section_table || document_.has_final_section ? document_.final_section : plain_section();
            const int value = margin_value(properties, static_cast<MarginField>(field));
            if (first) values[field] = value;
            else if (values[field] != value) values[field].reset();
            first = false;
        }
    }
    return values;
}

// Precompute all sections before mutation, preserving the final section's absence across Undo.
void Editor::format_margins(const MarginPatch& patch) {
    if (std::none_of(patch.begin(), patch.end(), [](const auto& value) { return value.has_value(); })) return;
    const auto targets = section_targets();
    std::vector<SectionProperties> replacements;
    bool different = false;
    for (const auto& ending : targets) {
        const auto before = ending ? document_.section_format(document_[ending->paragraph][ending->offset]) :
            document_.has_section_table || document_.has_final_section ? document_.final_section : plain_section();
        replacements.push_back(margins_change(before, patch));
        different = different || replacements.back() != before;
    }
    if (!different) return;
    change("margins", [&] {
        for (size_t target = 0; target < targets.size(); ++target) {
            if (targets[target]) document_.replace_section_break(*targets[target], replacements[target]);
            else {
                document_.final_section = replacements[target];
                document_.has_section_table = document_.has_final_section = true;
            }
        }
        relayout();
        moved();
    });
}
} // namespace ep
