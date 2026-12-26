#pragma once
// Word for DOS style sheets (.STY): named formatting that documents refer to by number.
//
// A sheet is an ordinary Word file of type 2. Its text is one 32-byte record per style, and each
// record carries the style's formatting. Seen in the ten sheets that came with Word 5.5 and in
// sheets Word saved. The code ranges are from Microsoft's 1989 format description.
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/worddoc.hpp"

namespace ep {

enum class StyleKind { Character, Paragraph, Section };

struct Style {
    int code = 0;                 // stc: the number documents store.
    std::string key;              // The one or two letters typed to apply it.
    std::u32string remark;        // Its description, up to 28 characters.
    FormatBytes characters;       // Letter formatting, of character and paragraph styles.
    FormatBytes paragraph;        // Paragraph formatting; for a section style, the section's.

    StyleKind kind() const;
    // Exact equality keeps unchanged sheet edits out of history.
    bool operator==(const Style&) const = default;
};

struct StyleSheet {
    WordInfo info;                // Header and summary, the same as a document's.
    std::vector<Style> styles;    // In the order of the file, which is the order Word lists them.

    const Style* find(int code) const;
    const Style* find_key(std::string_view key) const; // Capitals and small letters are the same.
};

constexpr int kNormalParagraphStyle = 30; // Paragraphs without formatting take this style if a sheet has it.

// Word's name for a style's number, such as "Heading 1" or "Paragraph 6"; empty for those not seen yet.
std::string style_name(int code);

// Describe effective formatting in plain words using integer measurements.
std::string style_description(const Style& style);

// A style that changes nothing yet: the start of a new definition.
Style plain_style(int code, const std::string& key, const std::u32string& remark);
// The styles every document can use without a sheet of its own.
StyleSheet normal_style_sheet();
// Whether a file name, with or without its folder, is the Normal sheet's.
bool is_normal_sheet_name(const std::string& path);

bool is_style_sheet(std::string_view bytes);
// Throws std::runtime_error for a damaged file. What isn't understood is listed in info.not_understood.
StyleSheet parse_style_sheet(std::string_view bytes);
// Throws std::runtime_error if something can't be written as Word would read it.
std::string format_style_sheet(const StyleSheet& sheet);

}  // namespace ep
