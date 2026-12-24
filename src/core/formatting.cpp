// Direct paragraph formatting; no work is added to ordinary typing commands here.
#include "core/formatting.hpp"
#include "core/editor.hpp"
#include <algorithm>
#include <cctype>
#include <stdexcept>

namespace ep {
namespace {
// The plain unstyled Standard prefix in MEMO/NEWS/REPORT/WINNERS is 3C 00 1E.
// Write ch.8 pp.112-113 specifies 240 twips and zero other measurements;
// MS 1989 Appendix PAP gives the Word flags and signed first-line measurement.
unsigned default_byte(size_t offset) {
    if (offset == 0) return 60; // Standard paragraph identity, direct properties.
    if (offset == 2) return 30; // Standard character variant.
    if (offset == 10) return 240; // Single line (12 pt).
    return 0;
}
// Read even a prefix ending in the middle of a measurement word.
unsigned property_byte(const FormatBytes& bytes, size_t offset) {
    return offset < bytes.size() ? static_cast<unsigned char>(bytes[offset]) : default_byte(offset);
}
// The public field order keeps the dialog independent of on-disk offsets.
size_t word_offset(ParagraphField field) {
    switch (field) {
        case ParagraphField::Left: return 6;
        case ParagraphField::Right: return 4;
        case ParagraphField::First: return 8;
        case ParagraphField::Spacing: return 10;
        case ParagraphField::Before: return 12;
        case ParagraphField::After: return 14;
        default: throw std::invalid_argument("Not a paragraph measurement");
    }
}
// Trim units and whitespace without locale-dependent numeric conversions.
std::string_view trimmed(std::string_view text) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) text.remove_prefix(1);
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) text.remove_suffix(1);
    return text;
}
} // namespace

// Microsoft Word 5.0 Binary File Format (19 May 1989), Appendix PAP:
// bytes 0/1 hold fStyled/stc and jc; words 4,6,8,10,12,14 hold
// dxaRight, dxaLeft, dxaLeft1, dyaLine, dyaBefore and dyaAfter.
// The FCHP/FPAP section defines omitted suffixes as default properties.
// Neither its PAP listing nor the samples prove every omitted default;
// zero is our plain screen fallback (including unstyled and single spacing).
ParagraphLayout paragraph_layout(const FormatBytes& bytes) {
    constexpr size_t style_byte = 0, alignment_byte = 1;
    constexpr size_t right_word = 4, left_word = 6, first_word = 8;
    constexpr size_t spacing_word = 10, before_word = 12, after_word = 14;
    constexpr unsigned styled_mask = 1, alignment_mask = 3; // Low PAP bit and low two alignment bits.
    constexpr unsigned style_shift = 1, byte_bits = 8; // Style follows fStyled; words are little endian.
    // Read each missing byte separately: a prefix may end halfway through a word.
    const auto byte = [&](size_t offset) -> unsigned {
        return offset < bytes.size() ? static_cast<unsigned char>(bytes[offset]) : 0;
    };
    const auto word = [&](size_t offset) -> int {
        return static_cast<int>(byte(offset) | (byte(offset + 1) << byte_bits));
    };
    // Word declares dxaLeft1 signed and describes the signed Auto line sentinel.
    const auto signed_word = [&](size_t offset) -> int {
        constexpr int sign_bit = 32768, word_range = 65536;
        const int value = word(offset);
        return value >= sign_bit ? value - word_range : value;
    };
    ParagraphLayout result;
    result.styled = (byte(style_byte) & styled_mask) != 0;
    result.style = byte(style_byte) >> style_shift;
    result.alignment = static_cast<ParagraphLayout::Alignment>(byte(alignment_byte) & alignment_mask);
    result.right = word(right_word);
    result.left = word(left_word);
    result.first = signed_word(first_word);
    // MS 1989 declares unsigned spacing, with only FFB0 (-80) as Auto.
    result.spacing = word(spacing_word) == 65456 ? -80 : word(spacing_word);
    result.before = word(before_word);
    result.after = word(after_word);
    // MS 1989 Appendix PAP, bytes 16–19 and btc/bsc definitions:
    // rhc occupies four bits; border kind and style occupy two each.
    constexpr size_t border_byte = 16, sides_byte = 17, shade_byte = 18, position_byte = 19;
    constexpr unsigned kind_shift = 4, style_shift_bits = 6, two_bits = 3;
    constexpr unsigned side_mask = 15, color_shift = 4, color_mask = 7, percent_mask = 127;
    result.border_type = (byte(border_byte) >> kind_shift) & two_bits;
    result.border_style = (byte(border_byte) >> style_shift_bits) & two_bits;
    result.border_sides = result.border_type == ParagraphLayout::BoxBorder ? side_mask : result.border_type == ParagraphLayout::SideBorders ? byte(sides_byte) & side_mask : 0;
    result.border_color = (byte(sides_byte) >> color_shift) & color_mask;
    result.shading = byte(shade_byte) & percent_mask;
    result.shading_color = (byte(position_byte) >> color_shift) & color_mask;
    // MS 1989 PAP byte 22: twenty four-byte slots, including the zero terminator.
    // Write chapter 8 p.112 gives the shared position and kind layout; Word's
    // leader bits are described in the local Old File Viewer reference.
    constexpr size_t tabs_begin = 22, tab_bytes = 4, tab_slots = 20;
    constexpr unsigned kind_mask = 7, leader_shift = 3, leader_mask = 7;
    for (size_t slot = 0; slot < tab_slots; ++slot) {
        const size_t offset = tabs_begin + slot * tab_bytes;
        const int position = word(offset);
        if (!position) break;
        result.tabs.push_back({position, byte(offset + 2) & kind_mask, (byte(offset + 2) >> leader_shift) & leader_mask});
    }
    std::sort(result.tabs.begin(), result.tabs.end(), [](const auto& first, const auto& second) { return first.position < second.position; });
    return result;
}

// Validate the actual storage width, including the reserved Auto bit pattern.
bool paragraph_value_valid(ParagraphField field, int value) {
    switch (field) {
        case ParagraphField::Alignment: return value >= 0 && value <= 3;
        case ParagraphField::KeepTogether: case ParagraphField::KeepNext: return value == 0 || value == 1;
        case ParagraphField::First: return value >= -32768 && value <= 32767;
        case ParagraphField::Spacing: return value == -80 || (value >= 0 && value <= 65535 && value != 65456);
        case ParagraphField::Left: case ParagraphField::Right:
        case ParagraphField::Before: case ParagraphField::After: return value >= 0 && value <= 65535;
        default: return false;
    }
}

// Decode one field for mixed-value comparison without expanding or changing its prefix.
int paragraph_value(const FormatBytes& bytes, ParagraphField field) {
    const unsigned flags = property_byte(bytes, 1);
    if (field == ParagraphField::Alignment) return static_cast<int>(flags & 3);
    if (field == ParagraphField::KeepTogether) return (flags & 4) != 0;
    if (field == ParagraphField::KeepNext) return (flags & 8) != 0;
    const size_t offset = word_offset(field);
    const int value = static_cast<int>(property_byte(bytes, offset) | (property_byte(bytes, offset + 1) << 8));
    if ((field == ParagraphField::First && value >= 32768) ||
        (field == ParagraphField::Spacing && value == 65456)) return value - 65536;
    return value;
}

// Extend only as far as the edited field, copying every existing unrelated byte.
FormatBytes paragraph_change(const FormatBytes& bytes, ParagraphField field, int value) {
    if (!paragraph_value_valid(field, value)) throw std::invalid_argument("Paragraph value is out of range");
    if (paragraph_value(bytes, field) == value) return bytes;
    FormatBytes changed = bytes;
    const bool flag = field == ParagraphField::Alignment || field == ParagraphField::KeepTogether || field == ParagraphField::KeepNext;
    const size_t offset = flag ? 1 : word_offset(field);
    const size_t required = offset + (flag ? 1 : 2);
    while (changed.size() < required) changed.push_back(static_cast<char>(default_byte(changed.size())));
    if (flag) {
        const unsigned mask = field == ParagraphField::Alignment ? 3 : field == ParagraphField::KeepTogether ? 4 : 8;
        const unsigned replacement = field == ParagraphField::Alignment ? static_cast<unsigned>(value) : value ? mask : 0;
        changed[1] = static_cast<char>((static_cast<unsigned char>(changed[1]) & ~mask) | replacement);
    } else {
        const auto word = static_cast<unsigned>(value) & 65535;
        changed[offset] = static_cast<char>(word & 255);
        changed[offset + 1] = static_cast<char>(word >> 8);
    }
    return changed;
}

// Convert a bounded decimal fraction with integer ratios, never locale or floating point.
std::optional<int> measurement_twips(std::string_view text, std::string_view usual_unit) {
    text = trimmed(text);
    bool negative = false;
    if (!text.empty() && (text.front() == '-' || text.front() == '+')) {
        negative = text.front() == '-';
        text.remove_prefix(1);
    }
    int64_t digits = 0, scale = 1;
    bool decimal = false, seen_digit = false;
    size_t position = 0;
    for (; position < text.size(); ++position) {
        const char letter = text[position];
        if (letter == '.' && !decimal) { decimal = true; continue; }
        if (letter < '0' || letter > '9') break;
        seen_digit = true;
        if (digits > 100000000 || (decimal && scale >= 1000000)) return {};
        digits = digits * 10 + letter - '0';
        if (decimal) scale *= 10;
    }
    if (!seen_digit) return {};
    std::string unit(trimmed(text.substr(position)));
    for (char& letter : unit) letter = static_cast<char>(std::tolower(static_cast<unsigned char>(letter)));
    if (unit.empty()) unit = usual_unit;
    int64_t numerator = 1440, denominator = scale;
    if (unit == "cm") { numerator = 72000; denominator *= 127; }
    else if (unit == "pt") numerator = 20;
    else if (unit == "li" || unit == "line" || unit == "lines") numerator = 240;
    else if (unit != "\"" && unit != "in") return {};
    const int64_t rounded = (digits * numerator + denominator / 2) / denominator;
    if (rounded > 65535) return {};
    return static_cast<int>(negative ? -rounded : rounded);
}

// Four decimal inch places round back to every twip while keeping common values short.
std::string measurement_label(int twips) {
    const int64_t absolute = twips < 0 ? -static_cast<int64_t>(twips) : twips;
    const int64_t units = (absolute * 10000 + 720) / 1440;
    std::string result = (twips < 0 ? "-" : "") + std::to_string(units / 10000);
    if (units % 10000) {
        std::string fraction = std::to_string(10000 + units % 10000).substr(1);
        while (fraction.back() == '0') fraction.pop_back();
        result += "." + fraction;
    }
    return result + "\"";
}

std::string distance_in_points(int twips) {
    const int absolute = twips < 0 ? -twips : twips;
    std::string result = (twips < 0 ? "-" : "") + std::to_string(absolute / 20);
    const int hundredths = absolute % 20 * 5;
    if (hundredths) {
        std::string fraction = std::to_string(100 + hundredths).substr(1);
        if (fraction.back() == '0') fraction.pop_back();
        result += "." + fraction;
    }
    return result + " pt";
}

// Paragraph formatting includes both touched endpoints, in either selection direction.
std::pair<size_t, size_t> Editor::paragraph_targets() const {
    if (const auto range = selection()) return {range->first.paragraph, range->second.paragraph};
    return {cursor_.paragraph, cursor_.paragraph};
}

// Opening a dialog inspects only its target range; typing never asks for this summary.
ParagraphPatch Editor::paragraph_values() const {
    ParagraphPatch values;
    const auto [first, last] = paragraph_targets();
    for (size_t field_index = 0; field_index < values.size(); ++field_index) {
        const auto field = static_cast<ParagraphField>(field_index);
        values[field_index] = paragraph_value(document_.para_format(first), field);
        for (size_t paragraph = first + 1; paragraph <= last && values[field_index]; ++paragraph)
            if (*values[field_index] != paragraph_value(document_.para_format(paragraph), field)) values[field_index].reset();
    }
    return values;
}

// Prevalidate the whole request before recording one reversible paragraph operation.
void Editor::format_paragraph(const ParagraphPatch& patch) {
    bool requested = false;
    for (size_t field_index = 0; field_index < patch.size(); ++field_index) {
        if (!patch[field_index]) continue;
        requested = true;
        if (!paragraph_value_valid(static_cast<ParagraphField>(field_index), *patch[field_index]))
            throw std::invalid_argument("Paragraph value is out of range");
    }
    if (!requested) return;
    const auto [first, last] = paragraph_targets();
    // External styles supply all geometry: direct edits must wait for style resolution.
    for (size_t paragraph = first; paragraph <= last; ++paragraph) {
        const auto& bytes = document_.para_format(paragraph);
        if (!bytes.empty() && (static_cast<unsigned char>(bytes[0]) & 1))
            throw std::invalid_argument("Paragraph uses an external style; its properties cannot yet be edited");
    }
    change("paragraph format", [&] {
        for (size_t paragraph = first; paragraph <= last; ++paragraph) {
            auto bytes = document_.para_format(paragraph);
            for (size_t field_index = 0; field_index < patch.size(); ++field_index)
                if (patch[field_index]) bytes = paragraph_change(bytes, static_cast<ParagraphField>(field_index), *patch[field_index]);
            document_.set_para_format(paragraph, bytes);
        }
        relayout();
        moved();
    });
}
} // namespace ep
