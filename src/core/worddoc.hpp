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
// The text, character formatting and paragraph formatting are read and
// written. Section breaks are read, to show them, but saved as page breaks.
// Page setup (sections), summary information, bookmarks and
// footnotes are not kept yet: they hold text positions that Electric Platen can't
// yet rebuild safely after editing.
#include <string>
#include <string_view>

#include "core/document.hpp"

namespace ep {

struct WordInfo {
    std::string header;        // the 128-byte header of the file read, if any
    int code_page = 437;
    bool has_extras = false;   // the file had blocks that saving won't keep
};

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
