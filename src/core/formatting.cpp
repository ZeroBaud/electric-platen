// Direct paragraph formatting; no work is added to ordinary typing commands here.
#include "core/formatting.hpp"
#include "core/editor.hpp"
#include <algorithm>
#include <cctype>
#include <map>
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
    constexpr unsigned kind_mask = 7, leader_shift = 3, leader_mask = 3;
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

namespace {
// Full four-byte records travel with a stop when its position changes.
struct StoredTab {
    int position; // Nonzero unsigned twips, as in Write ch.8 p.112 and MS 1989 PAP.
    FormatBytes bytes; // Includes uninterpreted flag bits and the alignment character.
    bool operator==(const StoredTab&) const = default; // Avoid expanding no-op prefixes.
};
// Decode the explicit table, rejecting duplicates and a missing twentieth-slot terminator.
std::vector<StoredTab> stored_tabs(const FormatBytes& bytes) {
    std::vector<StoredTab> stops;
    for (size_t slot = 0; slot < 20; ++slot) {
        const size_t offset = 22 + slot * 4;
        const int position = static_cast<int>(property_byte(bytes,offset) | (property_byte(bytes,offset+1)<<8));
        if (!position) return stops;
        if (slot == 19 || std::any_of(stops.begin(),stops.end(),[&](const StoredTab& stop) { return stop.position == position; }))
            throw std::invalid_argument("Tab table has duplicate stops or no terminator");
        FormatBytes record;
        for (size_t byte = offset; byte < offset+4; ++byte) record += static_cast<char>(property_byte(bytes,byte));
        stops.push_back({position,record});
    }
    return stops;
}
// Validate complete commands before a dialog or editor makes any change.
void validate_tab(const TabEdit& edit) {
    if (edit.action == TabEdit::ClearAll) return;
    if (edit.position <= 0 || edit.position > 65535 ||
        (edit.previous_position && (*edit.previous_position <= 0 || *edit.previous_position > 65535)) ||
        (edit.kind && *edit.kind > 3) || (edit.leader && *edit.leader > 3))
        throw std::invalid_argument("Tab position or choice is out of range");
}
// Update a descriptor while keeping the reserved flag bits and alignment character intact.
void set_tab(std::vector<StoredTab>& stops, const TabEdit& edit) {
    const int source = edit.previous_position.value_or(edit.position);
    auto found = std::find_if(stops.begin(),stops.end(),[&](const StoredTab& stop) { return stop.position == source; });
    StoredTab replacement{edit.position,FormatBytes(4,'\0')};
    if (found != stops.end()) replacement.bytes = found->bytes;
    if (source != edit.position && std::any_of(stops.begin(),stops.end(),[&](const StoredTab& stop) { return stop.position == edit.position; }))
        throw std::invalid_argument("A stop already occupies the new position");
    replacement.bytes[0] = static_cast<char>(edit.position & 255);
    replacement.bytes[1] = static_cast<char>(edit.position >> 8);
    // OFV's checked Word table: bits 0-2 kind, bits 3-4 leader; other bits survive.
    unsigned flags = static_cast<unsigned char>(replacement.bytes[2]);
    if (edit.kind) flags = (flags & ~7u) | *edit.kind;
    if (edit.leader) flags = (flags & ~24u) | (*edit.leader << 3);
    replacement.bytes[2] = static_cast<char>(flags);
    if (found != stops.end() && source == edit.position) { *found = replacement; return; }
    if (found != stops.end()) stops.erase(found);
    if (stops.size() >= 19) throw std::invalid_argument("Word stores at most 19 tab stops per paragraph");
    const auto next = std::find_if(stops.begin(),stops.end(),[&](const StoredTab& stop) { return stop.position > edit.position; });
    stops.insert(next,std::move(replacement));
}
} // namespace

// A staged sequence is replayed independently for each paragraph's existing ruler.
FormatBytes tabs_change(const FormatBytes& bytes, const std::vector<TabEdit>& edits) {
    if (edits.empty()) return bytes;
    auto stops = stored_tabs(bytes);
    const auto before = stops;
    for (const auto& edit : edits) {
        validate_tab(edit);
        if (edit.action == TabEdit::ClearAll) stops.clear();
        else if (edit.action == TabEdit::Clear)
            std::erase_if(stops,[&](const StoredTab& stop) { return stop.position == edit.position; });
        else set_tab(stops,edit);
    }
    if (stops == before) return bytes;
    FormatBytes result = bytes;
    const size_t required = 22 + stops.size()*4 + 2; // Only the position word terminates the table.
    while (result.size() < required) result += static_cast<char>(default_byte(result.size()));
    for (size_t stop = 0; stop < stops.size(); ++stop) result.replace(22+stop*4,4,stops[stop].bytes);
    result[22+stops.size()*4] = result[23+stops.size()*4] = 0;
    return result;
}

// A stop missing from even one paragraph has mixed kind and leader fields.
std::vector<TabState> tab_states(const std::vector<FormatBytes>& paragraphs) {
    struct Common {
        TabState state; // Current agreement on the descriptor's editable fields.
        size_t count = 0; // Paragraphs containing this position.
    };
    std::map<int,Common> common;
    for (const auto& bytes : paragraphs) {
        for (const auto& stop : stored_tabs(bytes)) {
            const unsigned flags = static_cast<unsigned char>(stop.bytes[2]);
            const unsigned kind = flags & 7, leader = (flags >> 3) & 3;
            auto& entry = common[stop.position];
            if (!entry.count) entry.state = {stop.position,kind,leader};
            else {
                if (entry.state.kind != kind) entry.state.kind.reset();
                if (entry.state.leader != leader) entry.state.leader.reset();
            }
            ++entry.count;
        }
    }
    std::vector<TabState> states;
    for (auto& [position,entry] : common) {
        if (entry.count != paragraphs.size()) { entry.state.kind.reset(); entry.state.leader.reset(); }
        states.push_back(entry.state);
    }
    return states;
}

// Precompute all changed property records before committing a single undoable edit.
void Editor::format_tabs(const std::vector<TabEdit>& edits) {
    if (edits.empty()) return;
    const auto [first,last] = paragraph_targets();
    std::vector<FormatBytes> replacement;
    for (size_t paragraph = first; paragraph <= last; ++paragraph) {
        const auto& bytes = document_.para_format(paragraph);
        if (!bytes.empty() && (static_cast<unsigned char>(bytes[0]) & 1))
            throw std::invalid_argument("Paragraph uses an external style; its tab stops cannot yet be edited");
        replacement.push_back(tabs_change(bytes,edits));
    }
    change("tabs",[&] {
        for (size_t paragraph = first; paragraph <= last; ++paragraph) document_.set_para_format(paragraph,replacement[paragraph-first]);
        relayout();
        moved();
    });
}

// MS 1989 Appendix A PAP, bytes 16-19: kind/style, sides/colour, shading, shading colour.
int border_value(const FormatBytes& bytes,BorderField field) {
    const unsigned border=property_byte(bytes,16), sides=property_byte(bytes,17);
    if (field==BorderField::Type) return (border>>4)&3;
    if (field==BorderField::Style) return border>>6;
    if (field==BorderField::Shading) return property_byte(bytes,18)&127;
    if (field==BorderField::BorderColor) return (sides>>4)&7;
    if (field==BorderField::ShadingColor) return (property_byte(bytes,19)>>4)&7;
    if (field<BorderField::Left || field>BorderField::Below) throw std::invalid_argument("Not a border property");
    const unsigned kind=(border>>4)&3;
    const unsigned shift=static_cast<unsigned>(field)-static_cast<unsigned>(BorderField::Left);
    return kind==1 ? 1 : kind==2 ? ((sides>>shift)&1) : 0;
}

// Three border kinds, four styles, four independent sides, percent and eight colour identities.
bool border_value_valid(BorderField field,int value) {
    if (value<0) return false;
    if (field==BorderField::Type) return value<=2;
    if (field==BorderField::Style) return value<=3;
    if (field==BorderField::Shading) return value<=100;
    if (field==BorderField::BorderColor || field==BorderField::ShadingColor) return value<=7;
    return field>=BorderField::Left && field<=BorderField::Below && value<=1;
}

// Side edits use effective box sides, so turning one side off does not erase the other three.
FormatBytes borders_change(const FormatBytes& bytes,const BorderPatch& patch) {
    bool requested=false;
    for (size_t field=0;field<patch.size();++field) if (patch[field]) {
        if (!border_value_valid(static_cast<BorderField>(field),*patch[field])) throw std::invalid_argument("Border value is out of range");
        requested=true;
    }
    if (!requested) return bytes;
    FormatBytes result=bytes;
    // Each masked edit materializes only the prefix that it actually needs.
    const auto set=[&](size_t offset,unsigned mask,unsigned value) {
        if ((property_byte(result,offset)&mask)==value) return;
        while (result.size()<=offset) result+=static_cast<char>(default_byte(result.size()));
        result[offset]=static_cast<char>((property_byte(result,offset)&~mask)|value);
    };
    if (patch[0]) set(16,48,static_cast<unsigned>(*patch[0])<<4);
    if (patch[1]) set(16,192,static_cast<unsigned>(*patch[1])<<6);
    bool side_edit=false;
    unsigned sides=0;
    for (size_t side=0;side<4;++side) {
        const auto field=static_cast<BorderField>(side+2);
        const auto value=patch[side+2];
        side_edit=side_edit || (value && *value!=border_value(bytes,field));
        if (value.value_or(border_value(bytes,field))) sides|=1u<<side;
    }
    if (side_edit || (patch[0]==2 && border_value(bytes,BorderField::Type)!=2)) {
        set(17,15,sides);
        if (!patch[0] || *patch[0]==2) set(16,48,32);
    }
    if (patch[6]) set(18,127,static_cast<unsigned>(*patch[6]));
    if (patch[7]) set(17,112,static_cast<unsigned>(*patch[7])<<4);
    if (patch[8]) set(19,112,static_cast<unsigned>(*patch[8])<<4);
    return result;
}

// Mixed side values compare visible borders rather than inactive side flags.
BorderPatch Editor::border_values() const {
    BorderPatch values;
    const auto [first,last]=paragraph_targets();
    for (size_t field=0;field<values.size();++field) {
        const auto property=static_cast<BorderField>(field);
        values[field]=border_value(document_.para_format(first),property);
        for (size_t paragraph=first+1;paragraph<=last && values[field];++paragraph)
            if (*values[field]!=border_value(document_.para_format(paragraph),property)) values[field].reset();
    }
    return values;
}

// Validate every target and preserve opaque bytes before entering the history boundary.
void Editor::format_borders(const BorderPatch& patch) {
    if (std::none_of(patch.begin(),patch.end(),[](const auto& field) { return field.has_value(); })) return;
    const auto [first,last]=paragraph_targets();
    std::vector<FormatBytes> replacement;
    for (size_t paragraph=first;paragraph<=last;++paragraph) {
        const auto& bytes=document_.para_format(paragraph);
        if (!bytes.empty() && (static_cast<unsigned char>(bytes[0])&1))
            throw std::invalid_argument("Paragraph uses an external style; its borders cannot yet be edited");
        replacement.push_back(borders_change(bytes,patch));
    }
    change("borders",[&] {
        for (size_t paragraph=first;paragraph<=last;++paragraph) document_.set_para_format(paragraph,replacement[paragraph-first]);
        relayout(); moved();
    });
}
} // namespace ep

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
