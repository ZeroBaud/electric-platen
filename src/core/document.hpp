#pragma once
// The document: a list of paragraphs. Each character and each paragraph also
// carries its formatting as Word for DOS stores it (raw bytes), so formatting
// read from a .DOC file survives editing and saving even where Electric Platen
// can't show or change it.
//
// Every paragraph ends in an invisible paragraph mark (what Enter puts in),
// which has character formatting of its own.
#include <cstdint>
#include <compare>
#include <functional>
#include <string>
#include <vector>

namespace ep {

struct Position {
    size_t paragraph = 0;    // paragraph index
    size_t offset = 0;  // characters into the paragraph
    auto operator<=>(const Position&) const = default;
};

// The formatting bytes of a character or a paragraph, exactly as in the file.
// Empty means Word's default. The format documents call them "CHP" (character
// properties) and "PAP" (paragraph properties).
using FormatBytes = std::string;

// Breaks. Word stores a page break and a section break as the same character
// (12) and tells them apart with a list of sections at the end of the file. In
// a Document a section break is a character of its own instead, so it moves and
// is deleted with the text around it: kFirstSectionBreak plus the number of
// its entry in Document::section_format(). These values lie just past the end
// of Unicode, so no real character can be mistaken for one.
// Word stores a form feed (character 12) for either explicit break.
constexpr char32_t kPageBreak = 12;
// First value beyond Unicode, reserved for a section-property index.
constexpr char32_t kFirstSectionBreak = 0x110000;
// Recognize an internal section marker, independent of its current text position.
constexpr bool is_section_break(char32_t character) { return character >= kFirstSectionBreak; }
// Recognize either explicit break that needs a rule of its own.
constexpr bool is_break(char32_t character) { return character == kPageBreak || is_section_break(character); }
// The character as files store it: both kinds of break are 12.
constexpr char32_t stored_char(char32_t character) { return is_break(character) ? kPageBreak : character; }

// The section that starts after a section break.
struct SectionStart {
    size_t number;      // counting from 1
    int columns;        // newspaper columns
    bool is_empty;      // the document ends here: nothing follows the break
};

// A paragraph as read from a file, before it goes into a Document.
struct ParagraphData {
    std::u32string text;
    std::vector<FormatBytes> char_formats;   // one per character of text (may be empty: all default)
    FormatBytes mark_format;                 // character formatting of the paragraph mark
    FormatBytes para_format;                 // formatting of the paragraph itself
};

class Document {
public:
    Document();
    explicit Document(std::vector<std::u32string> paragraphs);
    explicit Document(std::vector<ParagraphData> paragraphs);

    const std::vector<std::u32string>& paragraphs() const { return paragraphs_; }
    size_t size() const { return paragraphs_.size(); }
    const std::u32string& operator[](size_t index) const { return paragraphs_[index]; }

    // Formatting
    const FormatBytes& char_format(size_t paragraph, size_t offset) const {
        return char_formats_[char_format_ids_[paragraph][offset]];
    }
    const FormatBytes& mark_format(size_t paragraph) const { return char_formats_[mark_format_ids_[paragraph]]; }
    const FormatBytes& para_format(size_t paragraph) const { return para_formats_[para_format_ids_[paragraph]]; }

    // Sections. A section's formatting belongs to the break that ends it, as in
    // Word: the bytes are the file's "SEP" (section properties).
    // Keep the imported properties indexed by the internal section markers.
    void set_section_formats(std::vector<FormatBytes> formats) { section_formats_ = std::move(formats); }
    // Find the properties for a marker; unknown markers use defaults.
    const FormatBytes& section_format(char32_t section_break) const;
    // What starts after the section break at `position`.
    SectionStart section_after(Position position) const;

    // Applies `change` to every character from `first` up to, not including,
    // `last`, and to the paragraph marks between them. Either may come first.
    void format_range(Position first, Position last, const std::function<FormatBytes(const FormatBytes&)>& change);
    // Deletes the same range; returns where the cursor goes afterwards.
    Position erase_range(Position first, Position last);
    // Inserts text with the formatting given instead of its neighbour's.
    Position insert_formatted(Position position, std::u32string_view text, const FormatBytes& format);
    // Sets the formatting of the mark that ends the paragraph at `position`.
    void set_mark_format(Position position, const FormatBytes& format);

    // The nearest position that exists in the document.
    Position clamp(Position position) const;
    Position end() const { return {paragraphs_.size() - 1, paragraphs_.back().size()}; }

    // Each edit returns where the cursor goes afterwards. Typed text takes the
    // formatting of the character before it, as in Word.
    Position insert(Position position, std::u32string_view text);  // no newlines
    Position split(Position position);                             // Enter
    Position erase_before(Position position);                      // Backspace
    Position erase_at(Position position);                          // Delete

private:
    // The index of `format` in `formats`, adding it if it isn't there yet.
    uint32_t find_or_add(std::vector<FormatBytes>& formats, const FormatBytes& format);
    void join(size_t paragraph);   // joins paragraph para+1 onto para

    // Many characters share the same formatting, so each different one is kept
    // once in char_formats_ or para_formats_, and characters and paragraphs
    // hold its index there (its "id").
    std::vector<std::u32string> paragraphs_;
    std::vector<std::vector<uint32_t>> char_format_ids_;   // [paragraph][character], into char_formats_
    std::vector<uint32_t> mark_format_ids_;                // [paragraph], into char_formats_
    std::vector<uint32_t> para_format_ids_;                // [paragraph], into para_formats_
    std::vector<FormatBytes> char_formats_{FormatBytes()};   // index 0 is the default
    std::vector<FormatBytes> para_formats_{FormatBytes()};   // index 0 is the default
    std::vector<FormatBytes> section_formats_;               // see kFirstSectionBreak
};

}  // namespace ep
