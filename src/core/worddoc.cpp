#include "core/worddoc.hpp"

#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <vector>

#include "core/codepage.hpp"

namespace ep {

namespace {

// A Word file is made of 128-byte pages: a header page, the text, pages of
// character formatting, then pages of paragraph formatting.
constexpr size_t kPageSize = 128;

// Where each field sits in the header, in bytes. The name the format documents
// use is given beside it. (Write ch. 8.1 counts in 16-bit words, not bytes.)
constexpr size_t kIdentField = 0;               // wIdent: marks the file as Word or Write
constexpr size_t kFileTypeField = 2;            // dty
constexpr size_t kToolField = 4;                // wTool
constexpr size_t kTextEndField = 14;            // fcMac: position just past the text
// Page numbers of what follows the text and character formatting.
constexpr size_t kParaFormatPageField = 18;     // pnPara: paragraph formatting
constexpr size_t kFootnotePageField = 20;       // pnFntb: footnote table
constexpr size_t kSectionPageField = 22;        // pnSep: section properties
constexpr size_t kSectionTablePageField = 24;   // pnSetb: section table
constexpr size_t kPageTablePageField = 26;      // pnPgtb: page table
constexpr size_t kSummaryPageField = 28;        // pnSumd: summary information
// Fields only Word for DOS has (Old File Viewer, checked against the samples).
constexpr size_t kStyleSheet = 0x1E;            // style sheet file name
constexpr size_t kStyleSheetEnd = 0x60;
constexpr size_t kWritePageCountField = 0x60;   // pnMac in a Write file; zero in Word's
constexpr size_t kPrinterField = 0x62;          // printer driver name
constexpr size_t kPrinterEnd = 0x6A;
constexpr size_t kPageCountField = 0x6A;        // pnMac: number of pages in the file
constexpr size_t kVersionField = 0x74;
constexpr size_t kCodePageField = 0x7E;

constexpr uint16_t kWordIdent = 0xBE31, kWordIdentOle = 0xBE32, kWordTool = 0xAB00;
constexpr unsigned char kVersion55 = 7;   // what Word 5.5 writes in all its samples

// Numbers in the file are stored low byte first.
uint16_t read_u16(std::string_view bytes, size_t offset) {
    return static_cast<uint16_t>(static_cast<unsigned char>(bytes[offset]) |
                                 static_cast<unsigned char>(bytes[offset + 1]) << 8);
}
uint32_t read_u32(std::string_view bytes, size_t offset) {
    return read_u16(bytes, offset) | static_cast<uint32_t>(read_u16(bytes, offset + 2)) << 16;
}
void put16(std::string& bytes, size_t offset, uint16_t value) {
    bytes[offset] = static_cast<char>(value & 0xFF);
    bytes[offset + 1] = static_cast<char>(value >> 8);
}
void put32(std::string& bytes, size_t offset, uint32_t value) {
    put16(bytes, offset, static_cast<uint16_t>(value & 0xFFFF));
    put16(bytes, offset + 2, static_cast<uint16_t>(value >> 16));
}

[[noreturn]] void damaged(const std::string& why) { throw std::runtime_error("Damaged Word file: " + why); }

// A run: a stretch of text with the same formatting. It starts where the run
// before it ends. Positions count bytes from the start of the file (the
// format documents call a position "fc", and run_end "fcLim").
struct Run {
    uint32_t run_end;     // the first position after the run
    FormatBytes format;
};

// Reads the runs in the formatting pages from first_page up to, not including,
// last_page, stopping once they reach stop_at. Each page ("FOD page") holds:
//   bytes 0-3    position of the first text it covers
//   from byte 4  the runs, 6 bytes each ("FOD"): run_end (4 bytes), then where
//                its formatting is (2 bytes, "bfprop"), counted from byte 4;
//                0xFFFF means default formatting (not in the Write chapter,
//                but used by Word's own files)
//   then         the formatting ("FPROP"): a length byte, then that many bytes
//   byte 127     how many runs the page holds
std::vector<Run> read_format_pages(std::string_view bytes, size_t first_page, size_t last_page, uint32_t stop_at) {
    std::vector<Run> runs;
    const size_t whole_pages = bytes.size() / kPageSize;
    for (size_t page_number = first_page; page_number < std::min(last_page, whole_pages); ++page_number) {
        std::string_view page = bytes.substr(page_number * kPageSize, kPageSize);
        size_t run_count = static_cast<unsigned char>(page[127]);
        if (4 + run_count * 6 > 127) damaged("formatting page " + std::to_string(page_number));
        for (size_t run_index = 0; run_index < run_count; ++run_index) {
            uint32_t run_end = read_u32(page, 4 + 6 * run_index);
            uint16_t format_offset = read_u16(page, 8 + 6 * run_index);
            FormatBytes format;
            if (format_offset != 0xFFFF) {
                size_t length_at = 4 + static_cast<size_t>(format_offset);
                if (length_at >= 127) damaged("formatting entry on page " + std::to_string(page_number));
                size_t length = static_cast<unsigned char>(page[length_at]);
                if (length_at + 1 + length > 127) damaged("formatting entry on page " + std::to_string(page_number));
                format.assign(page.substr(length_at + 1, length));
            }
            if (!runs.empty() && run_end <= runs.back().run_end) damaged("formatting out of order");
            runs.push_back({run_end, std::move(format)});
        }
        if (!runs.empty() && runs.back().run_end >= stop_at) break;
    }
    return runs;
}

// A section of the document: where it ends, and its formatting.
struct Section {
    uint32_t section_end;   // the first position after the break that ends it
    FormatBytes format;
};

// Reads the list of sections ("SETB"): a count, a second count that isn't
// needed, then 10 bytes for each section ("SED"):
//   bytes 0-3    where it ends, counted from the start of the text
//   bytes 4-5    not used
//   bytes 6-9    where its formatting ("SEP") is in the file: a length byte,
//                then that many bytes; 0xFFFFFFFF in the closing entry, which
//                isn't a section
// Damage here loses the whole section table, never text or its formatting:
// trusting a valid prefix would mislabel sections after a damaged entry.
std::vector<Section> read_sections(std::string_view bytes) {
    // Each section descriptor (SED) occupies five 16-bit words.
    constexpr size_t kEntrySize = 10;
    // The final dummy SED has no section properties (fcSep = FFFFFFFF).
    constexpr uint32_t kNoFormat = 0xFFFFFFFF;
    std::vector<Section> sections;
    const size_t format_start = read_u16(bytes, kSectionPageField) * kPageSize;
    const size_t table_at = read_u16(bytes, kSectionTablePageField) * kPageSize;
    const size_t table_end = read_u16(bytes, kPageTablePageField) * kPageSize;
    const uint32_t text_length = read_u32(bytes, kTextEndField) - kPageSize;
    if (table_at == table_end) return sections;  // pnSetb = pnPgtb means no table
    if (format_start < kPageSize + text_length || format_start >= table_at ||
        table_end > bytes.size() || table_at > table_end || table_end - table_at < 4) return {};
    // SETB starts with csed and csedMax (two words); csed includes the dummy.
    const size_t section_count = read_u16(bytes, table_at);
    if (section_count < 2 || section_count > (table_end - table_at - 4) / kEntrySize) return {};
    uint32_t previous_end = 0;
    for (size_t section_index = 0; section_index < section_count; ++section_index) {
        const size_t entry_at = table_at + 4 + section_index * kEntrySize;
        const uint32_t section_end = read_u32(bytes, entry_at);  // cp: relative to text, not the file
        const uint32_t format_at = read_u32(bytes, entry_at + 6);  // fcSep: SED's fourth word
        if (section_end <= previous_end) return {};
        if (section_index + 1 == section_count) {
            // Samples put the dummy after the implicit final paragraph mark.
            if (format_at != kNoFormat || section_end > text_length + 1) return {};
            break;
        }
        if (section_end > text_length || format_at < format_start || format_at >= table_at) return {};
        // An interior section must end at a form feed, not at an arbitrary
        // character. A final section may instead end with the document itself.
        if (section_end < text_length && bytes[kPageSize + section_end - 1] != kPageBreak) return {};
        const size_t length = static_cast<unsigned char>(bytes[format_at]);  // SEP cch excludes itself
        if (length == 0 || length > table_at - format_at - 1) return {};
        sections.push_back({section_end + static_cast<uint32_t>(kPageSize),
                            FormatBytes(bytes.substr(format_at + 1, length))});
        previous_end = section_end;
    }
    return sections;
}

// The formatting that covers a position in the file.
const FormatBytes& format_at(const std::vector<Run>& runs, uint32_t file_position) {
    static const FormatBytes default_format;
    auto found = std::upper_bound(runs.begin(), runs.end(), file_position,
                                  [](uint32_t wanted, const Run& run) { return wanted < run.run_end; });
    return found == runs.end() ? default_format : found->format;
}

// Adds formatting pages holding `runs` to the end of `output`, in the layout
// read_format_pages describes. Runs fill a page from the top and formatting
// from the bottom, until they meet; identical formatting is stored once per
// page.
void write_format_pages(std::string& output, const std::vector<Run>& runs, uint32_t page_text_start) {
    size_t run_index = 0;
    do {
        std::string page(kPageSize, '\0');
        put32(page, 0, page_text_start);
        std::vector<std::pair<FormatBytes, size_t>> stored_formats;   // each with its offset
        size_t run_count = 0;
        size_t next_run_at = 4;       // moves down the page
        size_t formats_start = 127;   // moves up the page
        while (run_index < runs.size()) {
            const Run& run = runs[run_index];
            size_t format_offset = 0xFFFF;
            size_t space_needed = 6;
            auto found = std::find_if(stored_formats.begin(), stored_formats.end(),
                                      [&](const auto& stored) { return stored.first == run.format; });
            if (!run.format.empty() && found == stored_formats.end()) space_needed += 1 + run.format.size();
            if (next_run_at + space_needed > formats_start) break;
            if (!run.format.empty()) {
                if (found != stored_formats.end()) {
                    format_offset = found->second;
                } else {
                    formats_start -= 1 + run.format.size();
                    page[formats_start] = static_cast<char>(run.format.size());
                    page.replace(formats_start + 1, run.format.size(), run.format);
                    format_offset = formats_start - 4;
                    stored_formats.emplace_back(run.format, format_offset);
                }
            }
            put32(page, next_run_at, run.run_end);
            put16(page, next_run_at + 4, static_cast<uint16_t>(format_offset));
            next_run_at += 6;
            ++run_count;
            page_text_start = run.run_end;
            ++run_index;
        }
        if (run_count == 0 && run_index < runs.size()) throw std::runtime_error("Formatting too large to save");
        page[127] = static_cast<char>(run_count);
        output += page;
    } while (run_index < runs.size());
}

}  // namespace

bool is_word_file(std::string_view bytes) {
    if (bytes.size() < kPageSize) return false;
    uint16_t ident = read_u16(bytes, kIdentField);
    return (ident == kWordIdent || ident == kWordIdentOle) && read_u16(bytes, kFileTypeField) == 0 &&
           read_u16(bytes, kToolField) == kWordTool;
}

bool is_field(const FormatBytes& char_format) {
    return char_format.size() > 3 && (static_cast<unsigned char>(char_format[3]) & 0x40);
}

Document parse_word(std::string_view bytes, WordInfo& info) {
    if (!is_word_file(bytes)) damaged("not a Word document");
    // Write chapter 8.1: a non-zero word at byte 96 means Write, not Word.
    if (read_u16(bytes, kWritePageCountField) != 0) throw std::runtime_error("Microsoft Write files can't be opened yet");

    const uint32_t text_end = read_u32(bytes, kTextEndField);
    if (text_end < kPageSize || text_end > bytes.size()) damaged("text length");
    const size_t char_format_page = (text_end + kPageSize - 1) / kPageSize;   // Write ch. 8.1
    const size_t para_format_page = read_u16(bytes, kParaFormatPageField);
    const size_t footnote_page = read_u16(bytes, kFootnotePageField);
    if (para_format_page < char_format_page || para_format_page * kPageSize >= bytes.size())
        damaged("paragraph table position");

    info.header.assign(bytes.substr(0, kPageSize));
    info.code_page = supported_code_page(read_u16(bytes, kCodePageField));
    // Anything after the paragraph pages (footnotes, page setup, summary...).
    info.has_extras = std::max<size_t>(read_u16(bytes, kPageCountField), bytes.size() / kPageSize) > footnote_page;

    const auto char_runs = read_format_pages(bytes, char_format_page, para_format_page, text_end);
    const auto para_runs = read_format_pages(bytes, para_format_page, std::max(footnote_page, para_format_page + 1),
                                             text_end + 1);

    const auto sections = read_sections(bytes);
    std::vector<FormatBytes> section_formats;

    // Paragraphs end after CR LF or after a page/section break (FF). The
    // last paragraph's mark isn't stored: in Word's own files its run ends at
    // text_end + 1, one past the text.
    std::vector<ParagraphData> paragraphs;
    ParagraphData current;
    auto finish_paragraph = [&](uint32_t mark_position, FormatBytes mark_format) {
        current.para_format = format_at(para_runs, mark_position);
        current.mark_format = std::move(mark_format);
        paragraphs.push_back(std::move(current));
        current = ParagraphData();
    };
    for (uint32_t file_position = kPageSize; file_position < text_end; ++file_position) {
        unsigned char byte = static_cast<unsigned char>(bytes[file_position]);
        if (byte == 13 && file_position + 1 < text_end && bytes[file_position + 1] == '\n') {
            finish_paragraph(file_position + 1, format_at(char_runs, file_position));
            ++file_position;
            continue;
        }
        char32_t character = decode_byte(byte, info.code_page);
        if (byte == kPageBreak) {
            // It is a section break if a section ends right after it.
            auto section = std::find_if(sections.begin(), sections.end(), [&](const Section& candidate) {
                return candidate.section_end == file_position + 1;
            });
            if (section != sections.end()) {
                character = kFirstSectionBreak + static_cast<char32_t>(section_formats.size());
                section_formats.push_back(section->format);
            }
        }
        current.text.push_back(character);
        current.char_formats.push_back(format_at(char_runs, file_position));
        if (byte == kPageBreak) finish_paragraph(file_position, FormatBytes());
    }
    finish_paragraph(text_end, FormatBytes());
    Document document(std::move(paragraphs));
    document.set_section_formats(std::move(section_formats));
    return document;
}

std::string format_word(const Document& document, const WordInfo& info, size_t& unencodable) {
    unencodable = 0;
    const int code_page = info.header.size() == kPageSize ? info.code_page : 437;

    // Text and the runs of character and paragraph formatting.
    std::string text;
    std::vector<Run> char_runs, para_runs;
    auto add_char = [&](unsigned char byte, const FormatBytes& format) {
        text.push_back(static_cast<char>(byte));
        uint32_t run_end = static_cast<uint32_t>(kPageSize + text.size());
        if (!char_runs.empty() && char_runs.back().format == format) char_runs.back().run_end = run_end;
        else char_runs.push_back({run_end, format});
    };
    for (size_t paragraph_index = 0; paragraph_index < document.size(); ++paragraph_index) {
        const auto& paragraph_text = document[paragraph_index];
        const bool is_last = paragraph_index + 1 == document.size();
        for (size_t char_index = 0; char_index < paragraph_text.size(); ++char_index) {
            auto encoded = encode_char(stored_char(paragraph_text[char_index]), code_page);
            if (!encoded) ++unencodable;
            add_char(encoded.value_or('?'), document.char_format(paragraph_index, char_index));
            // A break always ends a paragraph in Word, even one typed mid-paragraph.
            if (is_break(paragraph_text[char_index]))
                para_runs.push_back({static_cast<uint32_t>(kPageSize + text.size()), document.para_format(paragraph_index)});
        }
        if (is_last) break;
        if (!paragraph_text.empty() && is_break(paragraph_text.back())) continue;   // the break is the mark
        add_char('\r', document.mark_format(paragraph_index));
        add_char('\n', document.mark_format(paragraph_index));
        para_runs.push_back({static_cast<uint32_t>(kPageSize + text.size()), document.para_format(paragraph_index)});
    }
    const uint32_t text_end = static_cast<uint32_t>(kPageSize + text.size());
    para_runs.push_back({text_end + 1, document.para_format(document.size() - 1)});

    // Header: the original's identity fields (style sheet, printer, version,
    // code page) are kept; page pointers are written fresh. Fields whose
    // meaning is unknown are left zero rather than copied stale.
    std::string output(kPageSize, '\0');
    put16(output, kIdentField, kWordIdent);
    put16(output, kToolField, kWordTool);
    output[kVersionField] = static_cast<char>(kVersion55);
    put16(output, kCodePageField, static_cast<uint16_t>(code_page));
    if (info.header.size() == kPageSize) {
        output.replace(kStyleSheet, kStyleSheetEnd - kStyleSheet,
                       info.header.substr(kStyleSheet, kStyleSheetEnd - kStyleSheet));
        output.replace(kPrinterField, kPrinterEnd - kPrinterField,
                       info.header.substr(kPrinterField, kPrinterEnd - kPrinterField));
        output[kVersionField] = info.header[kVersionField];
        put16(output, kCodePageField, read_u16(info.header, kCodePageField));
    }
    put32(output, kTextEndField, text_end);

    output += text;
    output.resize((output.size() + kPageSize - 1) / kPageSize * kPageSize, '\0');
    write_format_pages(output, char_runs, kPageSize);
    const size_t para_format_page = output.size() / kPageSize;
    write_format_pages(output, para_runs, kPageSize);
    const size_t end_page = output.size() / kPageSize;
    if (end_page > 0xFFFF) throw std::runtime_error("Document too large to save");

    // No footnotes, bookmarks, sections, page table or summary: every pointer
    // to them names the end of the file, which the Write chapter defines as
    // "none".
    put16(output, kParaFormatPageField, static_cast<uint16_t>(para_format_page));
    for (size_t field : {kFootnotePageField, kSectionPageField, kSectionTablePageField, kPageTablePageField,
                         kSummaryPageField, kPageCountField})
        put16(output, field, static_cast<uint16_t>(end_page));
    return output;
}

}  // namespace ep
