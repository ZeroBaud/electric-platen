#include "core/character.hpp"

#include <stdexcept>

namespace ep {

namespace {

// Size is the only byte whose default isn't zero: 24 half points, 12 point.
constexpr size_t kSizeByte = 2;
constexpr unsigned kDefaultHalfPoints = 24;

// Capitals and small capitals share two bits, holding one of these.
constexpr unsigned kNoCapitals = 0;
constexpr unsigned kAllCapitals = 1;
constexpr unsigned kSmallCapitals = 3;

// Where an attribute is stored: which byte, which bits of it, and how far
// those bits are shifted from the right-hand end of the byte.
struct FieldLocation {
    size_t byte_index;
    unsigned mask;
    unsigned shift;
};

FieldLocation location_of(CharacterField field) {
    switch (field) {
        // Byte 1: bold, italic, and the font code in the six bits above them.
        case CharacterField::Bold:            return {1, 0b00000001, 0};
        case CharacterField::Italic:          return {1, 0b00000010, 1};
        case CharacterField::Font:            return {1, 0b11111100, 2};
        // Byte 2: the size.
        case CharacterField::Size:            return {kSizeByte, 0b11111111, 0};
        // Byte 3: on/off attributes. Its 0b01000000 bit marks a field such as
        // the date (see is_field) and is deliberately not listed here.
        case CharacterField::Underline:       return {3, 0b00000001, 0};
        case CharacterField::Strike:          return {3, 0b00000010, 1};
        case CharacterField::DoubleUnderline: return {3, 0b00000100, 2};
        case CharacterField::Capitals:
        case CharacterField::SmallCapitals:   return {3, 0b00110000, 4};
        case CharacterField::Hidden:          return {3, 0b10000000, 7};
        // Byte 5: raised or lowered text.
        case CharacterField::Baseline:        return {5, 0b11111111, 0};
    }
    return {0, 0, 0};
}

}  // namespace

unsigned format_byte(const FormatBytes& format, size_t byte_index) {
    if (byte_index < format.size()) return static_cast<unsigned char>(format[byte_index]);
    return byte_index == kSizeByte ? kDefaultHalfPoints : 0;
}

int character_value(const FormatBytes& format, CharacterField field) {
    const FieldLocation location = location_of(field);
    const unsigned stored = (format_byte(format, location.byte_index) & location.mask) >> location.shift;
    if (field == CharacterField::Capitals) return stored == kAllCapitals;
    if (field == CharacterField::SmallCapitals) return stored == kSmallCapitals;
    // The baseline byte is signed: 128 to 255 stand for -128 to -1.
    if (field == CharacterField::Baseline)
        return stored < 128 ? static_cast<int>(stored) : static_cast<int>(stored) - 256;
    return static_cast<int>(stored);
}

FormatBytes character_change(FormatBytes format, CharacterField field, int new_value) {
    const FieldLocation location = location_of(field);
    if ((field == CharacterField::Font && (new_value < 0 || new_value > 63)) ||
        (field == CharacterField::Size && (new_value < 1 || new_value > 255)) ||
        (field == CharacterField::Baseline && (new_value < -128 || new_value > 127)))
        throw std::runtime_error("Character value out of range");

    unsigned to_store = static_cast<unsigned>(new_value) & 0xFF;
    if (field == CharacterField::Capitals || field == CharacterField::SmallCapitals) {
        // Turning off one kind of capitals must not turn off the other.
        if (!new_value && !character_value(format, field)) return format;
        to_store = !new_value ? kNoCapitals : field == CharacterField::Capitals ? kAllCapitals : kSmallCapitals;
    }

    const unsigned old_byte = format_byte(format, location.byte_index);
    const unsigned new_byte = (old_byte & ~location.mask) | ((to_store << location.shift) & location.mask);
    if (old_byte == new_byte) return format;

    // The byte may be one Word left out: fill in the defaults up to it first.
    while (format.size() <= location.byte_index)
        format.push_back(static_cast<char>(format_byte(format, format.size())));
    format[location.byte_index] = static_cast<char>(new_byte);
    return format;
}

CharacterKind character_kind(const FormatBytes& format) {
    // Each kind of formatting that needs a colour. Small capitals and
    // raised or lowered text share one, as there are only eight colours.
    // One formatting group and whether it occurs in this character.
    struct FormattingGroup { bool present; CharacterKind kind; };
    auto has = [&](CharacterField field) { return character_value(format, field) != 0; };
    const FormattingGroup groups[] = {
        {has(CharacterField::Italic), CharacterKind::Italic},
        {has(CharacterField::DoubleUnderline), CharacterKind::DoubleUnderline},
        {has(CharacterField::Strike), CharacterKind::Strike},
        {has(CharacterField::SmallCapitals) || has(CharacterField::Baseline), CharacterKind::CapitalsBaseline},
        {has(CharacterField::Hidden), CharacterKind::Hidden},
    };
    CharacterKind result = CharacterKind::Normal;
    for (const auto& group : groups) {
        if (!group.present) continue;
        // A second kind on the same character: no single colour fits.
        if (result != CharacterKind::Normal) return CharacterKind::Combination;
        result = group.kind;
    }
    return result;
}

// The bit "fSpecial" (MS 1989, CHP byte 3).
constexpr size_t kFieldMarkByte = 3;
constexpr unsigned kFieldMark = 0b01000000;

FormatBytes with_field_mark(FormatBytes format) {
    // Bytes that were left out get their defaults, or a missing size would become zero.
    while (format.size() <= kFieldMarkByte) format.push_back(static_cast<char>(format_byte(format, format.size())));
    format[kFieldMarkByte] = static_cast<char>(format_byte(format, kFieldMarkByte) | kFieldMark);
    return format;
}

FormatBytes without_field_mark(FormatBytes format) {
    if (format.size() > kFieldMarkByte)
        format[kFieldMarkByte] = static_cast<char>(format_byte(format, kFieldMarkByte) & ~kFieldMark);
    return format;
}

}  // namespace ep
