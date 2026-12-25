// Running paragraphs: MS 1989 Appendix PAP rhc and SEP yaRH1/yaRH2.
#include "core/editor.hpp"
#include <algorithm>
#include <stdexcept>

namespace ep {
namespace {
// Match the reviewed section dialogs: an imported terminal empty mark isn't a new section.
std::optional<Position> header_ending(const Document& document, size_t paragraph) {
    const auto ending = document.section_break_from({paragraph, 0});
    if (ending || document.has_final_section || paragraph + 1 != document.size() ||
        !document[paragraph].empty() || !paragraph) return ending;
    const auto& previous = document[paragraph - 1];
    if (!previous.empty() && is_section_break(previous.back())) return Position{paragraph - 1, previous.size() - 1};
    return ending;
}
} // namespace
// PAP byte 1, bit 5: line up with the left margin, rather than with the edge of the paper.
constexpr unsigned char kAtMargin = 32;
// PAP byte 16: bit 0 bottom, bit 1 odd, bit 2 even, bit 3 first page.
int header_value(const FormatBytes& bytes, HeaderField field) {
    const unsigned flags = bytes.size() > 16 ? static_cast<unsigned char>(bytes[16]) & 15 : 0;
    if (field == HeaderField::Kind) return !flags ? 0 : flags & 1 ? 2 : 1;
    if (field == HeaderField::First) return (flags & 8) != 0;
    if (field == HeaderField::Odd) return (flags & 2) != 0;
    if (field == HeaderField::Even) return (flags & 4) != 0;
    if (field == HeaderField::FromEdge) return flags && !(static_cast<unsigned char>(bytes[1]) & kAtMargin);
    throw std::invalid_argument("This setting belongs to the section, not the paragraph.");
}

// Running-head flags are independent even of external paragraph styles (MS 1989 PAP fStyled).
FormatBytes header_change(const FormatBytes& bytes, const HeaderPatch& patch) {
    for (size_t field = 0; field < 4; ++field)
        if (patch[field] && (*patch[field] < 0 || *patch[field] > (field == 0 ? 2 : 1)))
            throw std::invalid_argument("Choose Body text, Header or Footer, and the pages where it belongs.");
    if (const auto edge = patch[static_cast<size_t>(HeaderField::FromEdge)]; edge && (*edge < 0 || *edge > 1))
        throw std::invalid_argument("Line it up with the left margin or the edge of the paper.");
    const int kind = patch[0].value_or(header_value(bytes, HeaderField::Kind));
    unsigned flags = bytes.size() > 16 ? static_cast<unsigned char>(bytes[16]) & 15 : 0;
    if (!kind) flags = 0;
    else {
        // A new source needs pages even when a mixed selection leaves all page fields untouched.
        if (!flags && patch[0] && !patch[1] && !patch[2] && !patch[3]) flags = 14;
        flags = (flags & ~1u) | (kind == 2 ? 1u : 0u);
        const std::array<unsigned, 3> masks = {8, 2, 4};
        for (size_t field = 1; field < 4; ++field)
            if (patch[field]) flags = (flags & ~masks[field - 1]) | (*patch[field] ? masks[field - 1] : 0);
        if (!(flags & 14)) throw std::invalid_argument("Choose at least one page for the header or footer.");
    }
    const unsigned before = bytes.size() > 16 ? static_cast<unsigned char>(bytes[16]) & 15 : 0;
    // A new header lines up with the margin, as in Word. One that is there already keeps its place.
    const auto from_edge = patch[static_cast<size_t>(HeaderField::FromEdge)];
    const bool at_margin = !flags ? false : from_edge ? !*from_edge : !before || !header_value(bytes, HeaderField::FromEdge);
    if (flags == before && (!flags || at_margin == !header_value(bytes, HeaderField::FromEdge))) return bytes;
    auto result = paragraph_prefix(bytes, 17);
    result[16] = static_cast<char>((static_cast<unsigned char>(result[16]) & ~15u) | flags);
    result[1] = static_cast<char>((static_cast<unsigned char>(result[1]) & ~kAtMargin) | (at_margin ? kAtMargin : 0));
    return result;
}

// Distances are measured from the top edge for headers and the bottom edge for footers.
HeaderPatch Editor::header_footer_values() const {
    HeaderPatch common;
    const auto [first, last] = paragraph_targets();
    for (size_t field = 0; field < common.size(); ++field) {
        bool initial = true;
        for (size_t paragraph = first; paragraph <= last; ++paragraph) {
            const auto bytes = document_.shown_para_format(paragraph);
            std::optional<int> value;
            if (field != static_cast<size_t>(HeaderField::Distance)) value = header_value(bytes, static_cast<HeaderField>(field));
            else {
                const int kind = header_value(bytes, HeaderField::Kind);
                if (kind) {
                    const auto ending = header_ending(document_, paragraph);
                    const auto properties = ending ? document_.shown_section_format(document_[ending->paragraph][ending->offset]) :
                        document_.has_section_table || document_.has_final_section ? document_.shown_final_section() : plain_section();
                    value = kind == 1 ? properties.header_top : properties.page_height - properties.footer_top;
                }
            }
            if (initial) common[field] = value;
            else if (common[field] != value) common[field].reset();
            initial = false;
        }
    }
    return common;
}

// Where a header or footer of the cursor's section stands, before there is one.
int Editor::header_distance(bool footer) const {
    const auto ending = header_ending(document_, cursor_.paragraph);
    const auto properties = ending ? document_.shown_section_format(document_[ending->paragraph][ending->offset]) :
        document_.has_section_table || document_.has_final_section ? document_.shown_final_section() : plain_section();
    return footer ? properties.page_height - properties.footer_top : properties.header_top;
}

// Validate all paragraph flags and section distances before touching either representation.
void Editor::format_header_footer(const HeaderPatch& patch) {
    if (std::none_of(patch.begin(), patch.end(), [](const auto& value) { return value.has_value(); })) return;
    const auto [first, last] = paragraph_targets();
    std::vector<FormatBytes> paragraphs;
    struct Ending {
        std::optional<Position> position; // Break ending the section, or the final section.
        SectionProperties properties; // Staged distances, with unrelated properties unchanged.
    };
    std::vector<Ending> endings;
    bool different = false;
    for (size_t paragraph = first; paragraph <= last; ++paragraph) {
        const auto before = document_.direct_para_format(paragraph);
        const auto source_ending = header_ending(document_, paragraph);
        if (source_ending && source_ending->paragraph < paragraph)
            throw std::invalid_argument("Type text in the final empty paragraph before making it a header or footer.");
        paragraphs.push_back(header_change(before, patch));
        different = different || paragraphs.back() != before;
        if (!patch[4]) continue;
        const int kind = header_value(paragraphs.back(), HeaderField::Kind);
        if (!kind) throw std::invalid_argument("Choose Header or Footer before setting its distance from the page edge.");
        const auto ending = header_ending(document_, paragraph);
        auto found = std::find_if(endings.begin(), endings.end(), [&](const Ending& item) { return item.position == ending; });
        if (found == endings.end()) {
            endings.push_back({ending, ending ? document_.section_format(document_[ending->paragraph][ending->offset]) :
                document_.has_section_table || document_.has_final_section ? document_.final_section : plain_section()});
            found = endings.end() - 1;
        }
        auto& properties = found->properties;
        if (properties.styled) throw std::invalid_argument("This section uses a style sheet, so its header position can't be changed yet.");
        if (*patch[4] < 0 || *patch[4] > properties.page_height)
            throw std::invalid_argument("The distance must fit between the top and bottom of the page.");
        const auto distance = static_cast<uint16_t>(kind == 1 ? *patch[4] : properties.page_height - *patch[4]);
        auto& stored = kind == 1 ? properties.header_top : properties.footer_top;
        different = different || stored != distance;
        stored = distance;
    }
    if (!different) return;
    change("header footer", [&] {
        for (size_t paragraph = first; paragraph <= last; ++paragraph)
            document_.set_para_format(paragraph, paragraphs[paragraph - first]);
        for (const auto& ending : endings) {
            if (ending.position) document_.replace_section_break(*ending.position, ending.properties);
            else {
                document_.final_section = ending.properties;
                document_.has_section_table = document_.has_final_section = true;
            }
        }
        layout_.invalidate();
        relayout(); moved();
    });
}
} // namespace ep
