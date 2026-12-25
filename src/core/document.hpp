#pragma once
// The document: a list of paragraphs. Each character and each paragraph also
// carries its formatting as Word for DOS stores it (raw bytes), so formatting
// read from a .DOC file survives editing and saving even where Electric Platen
// can't show or change it.
//
// Every paragraph ends in an invisible paragraph mark (what Enter puts in),
// which has character formatting of its own.
#include <array>
#include <optional>
#include <memory>
#include <cstdint>
#include <compare>
#include <functional>
#include <string>
#include <vector>

#include "core/gap_list.hpp"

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
// The character that stands for an automatic footnote number (MS 1989, special character 5).
constexpr char32_t kNoteNumber = 5;
// The same for an annotation (special character 4). Word 5.5 counts both kinds together.
constexpr char32_t kAnnotationNumber = 4;
constexpr size_t kLongestAnnotationMark = 20; // As much as Word 5.5's box shows.
constexpr bool is_note_number(char32_t character) { return character == kNoteNumber || character == kAnnotationNumber; }
// Special characters shown as a value: the page, the date, the time or a footnote's number.
// Only when the character's formatting marks it as special too: see is_field().
constexpr bool is_shown_field(char32_t character) { return (character >= 1 && character <= 3) || is_note_number(character); }
constexpr char32_t kPageBreak = 12;
// First value beyond Unicode, reserved for a section-property index.
constexpr char32_t kFirstSectionBreak = 0x110000;
// Recognize an internal section marker, independent of its current text position.
constexpr bool is_section_break(char32_t character) { return character >= kFirstSectionBreak; }
// Recognize either explicit break that needs a rule of its own.
constexpr bool is_break(char32_t character) { return character == kPageBreak || is_section_break(character); }
// The character as files store it: both kinds of break are 12.
constexpr char32_t stored_char(char32_t character) { return is_break(character) ? kPageBreak : character; }

// Decoded section properties (SEP); omitted FSEP suffix fields use defaults.
// Base geometry: Write reference pp. 113-114; single column: WINNERS sample.
struct SectionProperties {
    bool styled = false; // fStyled: use the division style.
    unsigned style = 0; // stc: division style code.
    unsigned break_kind = 0; // bkc: how the next section starts.
    unsigned page_number_format = 0; // nfcPgn: printed number style.
    unsigned line_restart = 0; // lnc: line numbering restart policy.
    uint16_t page_height = 15840; // yaPage: measurement in twips.
    uint16_t page_width = 12240; // xaPage: measurement in twips.
    uint16_t first_page_number = 65535; // pgnStart: first page number, FFFF continues numbering.
    uint16_t top_margin = 1440; // yaTop: measurement in twips.
    uint16_t text_height = 12960; // dyaText: measurement in twips.
    uint16_t left_margin = 1800; // xaLeft: measurement in twips.
    uint16_t column_width = 8640; // dxaText: measurement in twips.
    unsigned running_head_code = 0; // rhc: reserved running head code.
    bool mirror_margins = false; // fMirrorMargins: swap margins on even pages.
    bool line_numbers = false; // fLnn: print line numbers.
    bool auto_page_number = false; // fAutoPgn: print page numbers.
    bool end_footnotes = false; // fEndFtns: footnotes at section end.
    unsigned columns = 1; // cColumns: newspaper column count; omitted means one.
    uint16_t header_top = 720; // yaRH1: distance in twips.
    uint16_t footer_top = 15120; // yaRH2: distance in twips, from the top of the page too.
    uint16_t column_spacing = 720; // dxaColumns: distance in twips.
    uint16_t gutter = 0; // dxaGutter: distance in twips.
    uint16_t page_number_top = 720; // yaPgn: distance in twips, from the top of the page even at the bottom.
    uint16_t page_number_left = 10440; // xaPgn: distance in twips.
    uint16_t line_number_distance = 576; // dxaLnn: distance in twips.
    unsigned line_number_increment = 1; // nLnnMod: line number interval.
    bool header_overlap = false; // fHardMargTop: allow header overlap.
    bool footer_overlap = false; // fHardMargBottom: allow footer overlap.
    bool page_number_bottom = false; // Word 5.5: place page number at bottom.
    unsigned page_number_alignment = 0; // Word 5.5: edge, right, centre, or left margin.
    // Compare meanings independently of the stored prefix length.
    bool operator==(const SectionProperties&) const = default;
};

// The section that starts after a section break.
struct SectionStart {
    size_t number;      // counting from 1
    int columns;        // newspaper columns
    bool is_empty;      // the document ends here: nothing follows the break
};

// A named place in paragraph text, including Word bookmark and note links.
struct Anchor {
    // The role this place has in Word's text tables.
    enum Kind {
        BookmarkStart, // First place in a named range.
        BookmarkEnd, // Place following the range's last character.
        NoteReference, // Reference character in body text.
        NoteText, // First paragraph of a note, always at offset zero.
        SequenceMark, // Character carrying a SQD numbering action.
        SequenceReference // Character referring to a sequence through a bookmark.
    };
    Kind kind = BookmarkStart; // Which table owns this place.
    size_t offset = 0; // Characters before this place in its paragraph.
    std::string name; // Bookmark or sequence name.
    unsigned value = 0; // SQD cached sequence value.
    unsigned action = 0; // SQD numbering action.
    std::string bookmark_name; // SQR bookmark being referred to.
    bool operator==(const Anchor&) const = default;
};

// A paragraph as read from a file, before it goes into a Document.
struct ParagraphData {
    std::u32string text;
    std::vector<FormatBytes> char_formats;   // one per character of text (may be empty: all default)
    FormatBytes mark_format;                 // character formatting of the paragraph mark
    FormatBytes para_format;                 // formatting of the paragraph itself
    std::vector<Anchor> anchors{}; // Places carried with text through history and clipboard.
    // Equal only if the text and every formatting byte are the same.
    bool operator==(const ParagraphData&) const = default;
};

// A paragraph as undo keeps it: formatting as numbers into its own document's
// tables, which only ever grow. Copying and comparing it is far cheaper than
// ParagraphData, but it means nothing to another document.
struct StoredParagraph {
    std::u32string text;
    std::vector<uint32_t> char_format_ids; // One per character.
    uint32_t mark_format_id = 0; // Formatting of the paragraph mark.
    uint32_t para_format_id = 0; // Formatting of the paragraph itself.
    std::vector<Anchor> anchors; // Places in the paragraph.
    bool operator==(const StoredParagraph&) const = default;
};

struct StyleSheet; // The parsed sheet is shared immutably; document bytes stay separate.

class Document {
public:
    Document();
    explicit Document(std::vector<std::u32string> paragraphs);
    explicit Document(std::vector<ParagraphData> paragraphs);
    // For a file reader that numbers the formats itself: number 0 must be the default in both lists.
    Document(std::vector<StoredParagraph> paragraphs, std::vector<FormatBytes> char_formats, std::vector<FormatBytes> para_formats);

    const GapList<std::u32string>& paragraphs() const { return paragraphs_; }
    size_t size() const { return paragraphs_.size(); }
    // Get ready, a little at a time, for an edit in this paragraph. Changes nothing
    // that can be seen; true once there is no more to do.
    bool prepare(size_t paragraph, size_t most_moves) {
        const bool text = paragraphs_.prepare(paragraph, most_moves);
        const bool formats = char_format_ids_.prepare(paragraph, most_moves);
        const bool anchors = anchors_.prepare(paragraph, most_moves);
        const bool marks = mark_format_ids_.prepare(paragraph, most_moves);
        const bool paragraph_formats = para_format_ids_.prepare(paragraph, most_moves);
        const bool stamps = stamps_.prepare(paragraph, most_moves);
        const bool sections = section_counts_.prepare(paragraph, most_moves);
        return text && formats && anchors && marks && paragraph_formats && stamps && sections;
    }
    const std::u32string& operator[](size_t index) const { return paragraphs_[index]; }

    // Bookmark ends, note and sequence marks in one paragraph, without copying its text.
    const std::vector<Anchor>& anchors(size_t paragraph) const { return anchors_[paragraph]; }
    // Bookmarks are not seen in the text, so changing them needs no new layout.
    void set_anchors(size_t paragraph, std::vector<Anchor> anchors) { anchors_[paragraph] = std::move(anchors); }
    // Export one paragraph without losing opaque formatting bytes.
    ParagraphData paragraph_data(size_t paragraph) const;
    // Replace complete paragraphs for history and formatted clipboard insertion.
    void splice(size_t first, size_t count, const std::vector<ParagraphData>& replacement);
    // The same pair for undo, within this document only.
    StoredParagraph stored_paragraph(size_t paragraph) const;
    // The same into a copy made earlier, reusing its memory.
    void store_paragraph(size_t paragraph, StoredParagraph& copy) const;
    void restore(size_t first, size_t count, const std::vector<StoredParagraph>& replacement);

    // A number that changes whenever the paragraph does, and is never used twice,
    // even by another document. Layout and the screen compare it to find what to redo.
    uint32_t stamp(size_t paragraph) const { return stamps_[paragraph]; }
    // Changes with every edit, and is never the same for two documents that differ.
    uint32_t version() const { return version_; }
    // How many paragraphs at the start and at the end no edit has touched since `version`.
    // Nothing if that was too many edits ago to know.
    struct Untouched { size_t before, after; };
    std::optional<Untouched> untouched_since(uint32_t version) const;
    // How many section breaks the paragraph holds, kept up to date by every edit.
    size_t section_breaks(size_t paragraph) const { return section_counts_[paragraph]; }
    // Equal numbers mean the same formatting; cheaper to compare than the bytes.
    uint32_t char_format_id(size_t paragraph, size_t offset) const { return char_format_ids_[paragraph][offset]; }
    const std::vector<uint32_t>& char_format_ids(size_t paragraph) const { return char_format_ids_[paragraph]; }
    uint32_t para_format_id(size_t paragraph) const { return para_format_ids_[paragraph]; }

    // Formatting
    const FormatBytes& char_format(size_t paragraph, size_t offset) const {
        return char_formats_[char_format_ids_[paragraph][offset]];
    }
    const FormatBytes& mark_format(size_t paragraph) const { return char_formats_[mark_format_ids_[paragraph]]; }
    const FormatBytes& para_format(size_t paragraph) const { return para_formats_[para_format_ids_[paragraph]]; }
    // Install display properties once per distinct stored format; an empty pointer detaches.
    void display_styles(std::shared_ptr<const StyleSheet> sheet);
    // Immutable attachment for history; reading it does not resolve any formats.
    std::shared_ptr<const StyleSheet> display_sheet() const { return style_sheet_; }
    // Whether display properties are available, without changing stored formats.
    bool has_display_styles() const { return static_cast<bool>(style_sheet_); }
    // Display accessors retain the ordinary format-table path when no sheet is attached.
    const FormatBytes& shown_char_format(size_t paragraph, size_t offset) const {
        return style_sheet_ ? shown_letters(paragraph, char_format_ids_[paragraph][offset]) : char_format(paragraph, offset);
    }
    // The paragraph mark inherits the same letters as empty character runs.
    const FormatBytes& shown_mark_format(size_t paragraph) const {
        return style_sheet_ ? shown_letters(paragraph, mark_format_ids_[paragraph]) : mark_format(paragraph);
    }
    // Geometry and dialogs use resolved paragraph properties, never the writer.
    const FormatBytes& shown_para_format(size_t paragraph) const {
        return style_sheet_ ? shown_paragraphs_[para_format_ids_[paragraph]] : para_format(paragraph);
    }
    // Section-style substitution uses documented SEP fields; direct sections remain literal.
    const SectionProperties& shown_section_format(char32_t marker) const;
    // The final section has no text marker, so resolve its public stored properties separately.
    const SectionProperties& shown_final_section() const;
    // Full effective properties for a direct edit, retaining a resolved style's identity.
    FormatBytes direct_para_format(size_t paragraph) const;
    // Resolve inherited/reference letters before a direct change; offset at the end means the mark.
    FormatBytes direct_char_format(size_t paragraph, size_t offset) const;
    // Intern direct paragraph edits without copying text or character properties.
    void set_para_format(size_t paragraph, const FormatBytes& format);

    // Sections. A section's formatting belongs to the break that ends it, as in
    // Word: these are the file's "SEP" (section properties).
    // Keep the imported properties indexed by the internal section markers.
    void set_section_formats(std::vector<SectionProperties> formats);
    // Intern copied section properties and return a valid marker in this document.
    char32_t import_section(const SectionProperties& properties);
    // Find the properties for a marker; unknown markers use defaults.
    const SectionProperties& section_format(char32_t section_break) const;
    // The section break that ends the section at a position; none in the last section.
    std::optional<Position> section_break_from(Position position) const;
    // Give the section that ends at this break other properties.
    void replace_section_break(Position position, const SectionProperties& properties);
    bool has_section_table = false; // Whether SETB existed, even without explicit breaks.
    // The last section has no break here: its properties are kept beside the text. A Word file
    // does end it with a break, followed by an empty paragraph whose formats are kept too.
    bool has_final_section = false; // The last section has its own properties.
    SectionProperties final_section; // SEP for text after the last explicit section break.
    FormatBytes closing_mark_format, closing_para_format; // Of the paragraph behind the closing break.
    // What starts after the section break at `position`.
    SectionStart section_after(Position position) const;

    // Applies `change` to every character from `first` up to, not including,
    // `last`, and to the paragraph marks between them. Either may come first.
    void format_range(Position first, Position last, const std::function<FormatBytes(const FormatBytes&)>& change, bool resolve_styles = false);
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
    std::shared_ptr<const StyleSheet> style_sheet_; // Immutable source of the display caches.
    std::vector<FormatBytes> shown_characters_, shown_paragraphs_, paragraph_letters_; // Indexed by existing format IDs.
    std::vector<std::optional<SectionProperties>> shown_sections_; // Allocated only with a sheet, decoded once per revision.
    // Extend only the newly interned format; rendering never searches the sheet.
    void extend_style_formats();
    // Empty character format inherits letters from the paragraph's style.
    const FormatBytes& shown_letters(size_t paragraph, uint32_t format) const {
        return format ? shown_characters_[format] : paragraph_letters_[para_format_ids_[paragraph]];
    }
    // Resolve a documented section reference without overlaying unobserved direct changes.
    const SectionProperties& shown_section(const SectionProperties& stored) const;
    // The index of `format` in `formats`, adding it if it isn't there yet.
    uint32_t find_or_add(std::vector<FormatBytes>& formats, const FormatBytes& format);
    void join(size_t paragraph);   // joins paragraph para+1 onto para

    // Many characters share the same formatting, so each different one is kept
    // once in char_formats_ or para_formats_, and characters and paragraphs
    // hold its index there (its "id").
    GapList<std::vector<Anchor>> anchors_; // One collection of places per paragraph.
    // Remove character-owned places and move the remaining places after deletion.
    void erase_anchors(Position position);
    // Remove formerly forward bookmarks that deletion has collapsed.
    void remove_collapsed(const std::vector<std::string>& names);
    // Names of bookmarks whose start currently precedes their end.
    std::vector<std::string> forward_bookmarks() const;
    GapList<std::u32string> paragraphs_;
    GapList<std::vector<uint32_t>> char_format_ids_;   // [paragraph][character], into char_formats_
    GapList<uint32_t> mark_format_ids_;                    // [paragraph], into char_formats_
    GapList<uint32_t> para_format_ids_;                    // [paragraph], into para_formats_
    std::vector<FormatBytes> char_formats_{FormatBytes()};   // index 0 is the default
    std::vector<FormatBytes> para_formats_{FormatBytes()};   // index 0 is the default
    std::vector<SectionProperties> section_formats_;               // see kFirstSectionBreak
    GapList<uint32_t> stamps_;                                     // [paragraph], see stamp()
    GapList<uint32_t> section_counts_;                             // [paragraph], see section_breaks()
    void touch(size_t paragraph);   // gives a changed paragraph a new stamp
    // The last few edits, so that whoever follows the document need not look through all of
    // it for what changed. Each one leads from one version to the next.
    struct Edit { uint32_t from_version = 0; Untouched untouched{}; };
    static constexpr size_t kEditsRemembered = 16;
    std::array<Edit, kEditsRemembered> recent_edits_{};
    size_t next_edit_ = 0;          // the oldest one, to be overwritten next
    uint32_t version_ = 0;
    // Note an edit that left this many paragraphs at the start and at the end alone.
    void note_edit(size_t before, size_t after);
    void renew_records();           // stamps and counts for a whole new document
    // Keep stamps and counts in step with paragraphs replaced from `first` on.
    void replace_records(size_t first, size_t removed, size_t added);
};

}  // namespace ep
