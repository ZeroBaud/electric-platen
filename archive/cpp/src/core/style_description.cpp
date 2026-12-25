// Plain descriptions share the existing integer decoders; they are built only in dialogs.
#include "core/style_sheet.hpp"
#include "core/character.hpp"
#include "core/formatting.hpp"
#include "core/layout.hpp"

namespace ep {
namespace {
// Said when a definition holds something the format's sources don't explain; saving keeps it as it was.
const char* const kNotUnderstood = "This style holds something Electric Platen doesn't know yet. It is kept as it is.";

// Points with a half where there is one, such as 10.5 pt.
std::string size_label(int half_points) {
    return std::to_string(half_points / 2) + (half_points % 2 ? ".5 pt" : " pt");
}
// What the letters look like, leaving out whatever is standard.
void describe_letters(const FormatBytes& letters, std::vector<std::string>& parts) {
    parts.push_back(size_label(static_cast<int>(character_value(letters, CharacterField::Size))));
    if (const auto font = character_value(letters, CharacterField::Font)) parts.push_back("font " + std::to_string(font));
    for (const auto& [field, name] : {std::pair{CharacterField::Bold, "bold"}, {CharacterField::Italic, "italic"},
        {CharacterField::Underline, "underlined"}, {CharacterField::DoubleUnderline, "double underlined"},
        {CharacterField::Strike, "strikethrough"}, {CharacterField::Capitals, "capitals"},
        {CharacterField::SmallCapitals, "small capitals"}, {CharacterField::Hidden, "hidden"}})
        if (character_value(letters, field)) parts.push_back(name);
}
// How the paragraph is laid out, leaving out whatever is standard.
void describe_paragraph(const FormatBytes& properties, std::vector<std::string>& parts) {
    const auto paragraph = paragraph_layout(properties);
    const char* alignment[] = {"left aligned", "centered", "right aligned", "justified"};
    parts.push_back(alignment[static_cast<int>(paragraph.alignment)]);
    if (paragraph.left) parts.push_back("left indent " + measurement_label(paragraph.left));
    if (paragraph.right) parts.push_back("right indent " + measurement_label(paragraph.right));
    if (paragraph.first) parts.push_back("first line " + measurement_label(paragraph.first));
    if (paragraph.before) parts.push_back(distance_in_points(paragraph.before) + " before");
    if (paragraph.after) parts.push_back(distance_in_points(paragraph.after) + " after");
    // Zero means nothing was stored, which prints as single spacing.
    constexpr int single_spacing = 240, auto_spacing = -80; // One line in twips; Word's mark for following the font.
    if (paragraph.spacing == auto_spacing) parts.push_back("automatic line spacing");
    else if (paragraph.spacing && paragraph.spacing != single_spacing)
        parts.push_back("line spacing " + distance_in_points(paragraph.spacing));
    if (const auto stops = tab_states({properties}).size())
        parts.push_back(std::to_string(stops) + (stops == 1 ? " tab stop" : " tab stops"));
    if (paragraph.border_type) parts.push_back("border");
    if (paragraph.shading) parts.push_back(std::to_string(paragraph.shading) + "% shading");
}
// Whether these properties only point to another style, which Word's sheets were never seen to do.
bool points_elsewhere(const FormatBytes& properties) {
    return !properties.empty() && (static_cast<unsigned char>(properties.front()) & 1);
}
} // namespace

// A sentence for the styles boxes, such as "Paragraph: 12 pt, bold, centered, 24 pt after."
std::string style_description(const Style& style) {
    std::vector<std::string> parts;
    std::string kind = "Section: ";
    if (style.kind() == StyleKind::Section) {
        WordInfo information;
        const auto properties = decode_section(style.paragraph, information);
        if (!information.not_understood.empty() || properties.styled) return kNotUnderstood;
        parts.push_back(std::to_string(properties.columns) + (properties.columns == 1 ? " column " : " columns ") +
                        measurement_label(static_cast<int>(properties.column_width)) + " wide");
        parts.push_back("page " + measurement_label(static_cast<int>(properties.page_width)) + " by " +
                        measurement_label(static_cast<int>(properties.page_height)));
    } else {
        const bool paragraph = style.kind() == StyleKind::Paragraph;
        if (points_elsewhere(style.characters) || (paragraph && points_elsewhere(style.paragraph))) return kNotUnderstood;
        kind = paragraph ? "Paragraph: " : "Character: ";
        describe_letters(style.characters, parts);
        if (paragraph) describe_paragraph(style.paragraph, parts);
    }
    std::string description = kind;
    for (size_t part = 0; part < parts.size(); ++part) description += (part ? ", " : "") + parts[part];
    return description + ".";
}
} // namespace ep
