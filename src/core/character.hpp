#pragma once
// Reads and changes single character attributes (bold, font, size...) inside
// the raw formatting bytes Word for DOS stores for each character. The format
// documents call those bytes a "CHP" (character properties).
//
// Where each attribute lives, and what missing bytes mean, is recorded with
// sources in docs/reference/word-doc-format/README.md.
#include "core/document.hpp"

namespace ep {

enum class CharacterField {
    Bold, Italic, Underline, Strike, DoubleUnderline, Capitals, SmallCapitals, Hidden,
    Baseline,   // raised (above 0) or lowered (below 0), in half points
    Font,       // Word's font code, 0 to 63; the printer description names it
    Size,       // in half points: 24 is 12 point
};

// The text colour that marks formatting a terminal can't draw, such as italic.
// Normal means the formatting already shows (bold, underline, all capitals).
// Magenta means two or more kinds that each need a colour.
enum class CharacterColour { Normal, Yellow, Green, Red, Cyan, Black, Magenta };
CharacterColour character_colour(const FormatBytes& format);

// One formatting byte. Word leaves out trailing bytes that hold the default,
// so a byte past the end reads as its default value.
unsigned format_byte(const FormatBytes& format, size_t byte_index);

// The value of an attribute: 0 or 1 for the on/off ones, otherwise a number in
// the units given above.
int character_value(const FormatBytes& format, CharacterField field);

// A copy of `format` with one attribute changed and every other bit kept.
// Throws std::runtime_error if a font, size or baseline is out of range.
FormatBytes character_change(FormatBytes format, CharacterField field, int new_value);

// A copy of `format` for ordinary text: without the mark that makes a
// character a field, such as the date (see is_field in worddoc.hpp).
FormatBytes without_field_mark(FormatBytes format);

}  // namespace ep
