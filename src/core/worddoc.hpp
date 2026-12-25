#pragma once
// Word for DOS document files (.DOC), versions up to 5.5.
//
// Sources (docs/reference/word-doc-format/README.md):
//  - Microsoft Windows 3.1 Programmer's Reference vol. 4, ch. 8 "Write File
//    Format": header, 128-byte pages, character and paragraph FOD pages.
//    Word for DOS shares this layout.
//  - Old File Viewer's "Microsoft Word for DOS file format" page and libwps's
//    DosWord.cpp for the Word-only header fields and control characters.
//  - Word 5.5's own sample files, which settle what the sources leave open.
//
// Text, character and paragraph formatting, sections and summary are rebuilt
// from document values. Footnote links, bookmarks and sequences are rebuilt from anchors.
#include <string>
#include <string_view>

#include "core/document.hpp"

namespace ep {

// Decoded document header values and the current import limitation flag.
struct WordInfo {
    // Header values (FIB), decoded independently of their disk representation.
    std::string style_sheet_name;  // szSsht: attached style sheet path.
    std::string printer_name;      // rgchPrtNm: printer description name.
    int code_page = 437;           // codepage: zero means the original IBM character set.
    bool was_formatted = false;   // fAsvFormatted: retained as observed in Word 5.5 files.
    bool mark_revisions = false;  // DOP fMarkRev: record revisions.
    unsigned revision_text = 0;   // revText: presentation of inserted text.
    unsigned revision_bar = 0;    // revBar: revision bar position.
    bool widow_control = false;   // fWidowControl: prevent isolated lines.
    bool print_hidden = false;    // fSeeHidden: include hidden text when printing.
    bool print_outline = false;   // fOutLine: print outline view.
    uint16_t printer_checksum = 0; // prid: identifies the pagination printer.
    uint16_t default_tab_width = 0; // dxaTab: default tab spacing in twips.
    uint16_t style_checksum = 0;   // sshtsum: identifies the attached style sheet.
    bool has_summary = false; // Whether summary information exists.
    std::string title; // Summary szTitle.
    std::string author; // Summary szAuthor.
    std::string operator_name; // Summary szOperator.
    std::string keywords; // Summary szKeyword.
    std::string comments; // Summary szComments.
    std::string summary_version; // Summary szVersion.
    std::string revision_date; // Summary rgchRevDate: eight characters.
    std::string creation_date; // Summary rgchCreateDate: eight characters.
    uint32_t summary_text_length = 0; // lcchDoc: recalculated on save.
    unsigned revision_century = 0; // Summary byte 18, new in Word 5.5: 0 = 19xx, 1 = 20xx.
    unsigned creation_century = 0; // Summary byte 19, the same for the creation date.
    std::vector<std::string> not_understood; // Plain explanations that prevent Word saving.
};

// Encode established section fields for recording a section style.
std::string encode_section(const SectionProperties& section);
// Decode documented section fields for document and style-sheet display alike.
SectionProperties decode_section(std::string_view prefix, WordInfo& info);

bool is_word_file(std::string_view bytes);

// Throws std::runtime_error for a damaged file or a format not handled.
Document parse_word(std::string_view bytes, WordInfo& info);

// `unencodable` counts characters not in the code page (written as '?').
std::string format_word(const Document& document, const WordInfo& info, size_t& unencodable);

// Word's control characters inside paragraphs (libwps DosWord.cpp).
constexpr char32_t kTab = 9;
constexpr char32_t kNewLine = 11;      // Shift+Enter: new line, same paragraph
// Character 12 is a page or section break and ends a paragraph: see kPageBreak
// in document.hpp.
constexpr char32_t kColumnBreak = 14;
constexpr char32_t kSoftHyphen = 31;

// Whether a character is a field (1 page number, 2 date, 3 time, 4 annotation
// and 5 footnote references, ...) and not literal text. The file marks them
// with bit 6 of byte 3 of the character's formatting.
bool is_field(const FormatBytes& char_format);

}  // namespace ep
