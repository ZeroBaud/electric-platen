#include "core/worddoc.hpp"

#include <algorithm>
#include <array>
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
constexpr size_t kBookmarkPageField = 22;        // pnBkmk: bookmarks or section-property storage
constexpr size_t kSectionTablePageField = 24;   // pnSetb: section table
constexpr size_t kBufferTablePageField = 26;      // pnBftb: buffer table, or section table limit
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
// Word 5.5's own number. With a lower one it ignores what only 5.5 knows, such as a page number at
// the bottom or in the center (seen in Word itself). It also says that paragraph heights are stored.
constexpr unsigned char kWriterVersion = 7;
// DOP begins at FIB byte 108 and contains flags followed by three words.
constexpr size_t kDocumentOptions = 108;
// The autosave flags follow the version byte; bit zero is fAsvFormatted.
constexpr size_t kAutosaveFlags = 117;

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

// Where a positioned paragraph or picture stands is in the last 6 of the 108 bytes of paragraph
// properties. Word 5.5 writes all 108, but gives their length as 102, and reads them back the same way.
// Seen in files it saved with Format > Position, and in its own NEWS.DOC.
constexpr size_t kPositionedLength = 102;
constexpr size_t kPositionedSize = 108;
// What Word writes there for an ordinary paragraph: left (-80), in line (-70), one column wide (-90).
constexpr std::string_view kStandardPosition("\xB0\xFF\xBA\xFF\xA6\xFF", 6);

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
        if (read_u32(page, 0) != (runs.empty() ? kPageSize : runs.back().run_end))
            damaged("formatting page starts at an unexpected text position");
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
                if (length == kPositionedLength && length_at + 1 + kPositionedSize <= 127) {
                    // Electric Platen up to 0.3.0 left the 6 bytes out: other formatting may begin there.
                    bool taken = false;
                    for (size_t other = 0; other < run_count; ++other) {
                        const size_t start = 4 + static_cast<size_t>(read_u16(page, 8 + 6 * other));
                        taken = taken || (start > length_at && start < length_at + 1 + kPositionedSize);
                    }
                    if (!taken) length = kPositionedSize;
                }
                format.assign(page.substr(length_at + 1, length));
            }
            if (!runs.empty() && run_end <= runs.back().run_end) damaged("formatting out of order");
            runs.push_back({run_end, std::move(format)});
        }
        if (!runs.empty() && runs.back().run_end >= stop_at) break;
    }
    return runs;
}

// What Word takes for the section bytes a file leaves out. The page size and margins are on pp. 113-114
// of the Write reference. The rest was seen in Word 5.5: it wrote only 17 bytes for a number at the top,
// and all of these for a number at the bottom, while its box showed the same values both times.
std::string standard_section() {
    std::string bytes(34, '\0'); // Full SEP size in MS 1989.
    put16(bytes, 2, 15840); // page height
    put16(bytes, 4, 12240); // page width
    put16(bytes, 6, 65535); // page numbers continue
    put16(bytes, 8, 1440); // top margin
    put16(bytes, 10, 12960); // height of the text
    put16(bytes, 12, 1800); // left margin
    put16(bytes, 14, 8640); // width of the text
    bytes[17] = 1; // one column
    put16(bytes, 18, 720); // header, from the top of the page
    put16(bytes, 20, 15120); // footer, from the top of the page
    put16(bytes, 22, 720); // space between columns
    put16(bytes, 26, 720); // page number, from the top of the page
    put16(bytes, 28, 10440); // page number, from the left edge
    put16(bytes, 30, 576); // line numbers, from the text
    bytes[32] = 1; // every line is numbered
    return bytes;
}

// Expand FSEP against default SEP values (MS 1989, FSEP and SEP).
SectionProperties decode_section(std::string_view prefix, WordInfo& info) {
    std::string expanded = standard_section();
    expanded.replace(0, std::min(prefix.size(), expanded.size()), prefix.substr(0, 34));
    if (prefix.size() > 34) info.not_understood.push_back("Section properties exceed the documented 34 bytes.");
    if ((static_cast<unsigned char>(expanded[33]) & 0xE0) != 0)
        info.not_understood.push_back("Section properties contain unexplained bits in the last byte.");
    SectionProperties result;
    result.styled = (static_cast<unsigned char>(expanded[0]) >> 0) & 1;
    result.style = (static_cast<unsigned char>(expanded[0]) >> 1) & 127;
    result.break_kind = (static_cast<unsigned char>(expanded[1]) >> 0) & 7;
    result.page_number_format = (static_cast<unsigned char>(expanded[1]) >> 3) & 7;
    result.line_restart = (static_cast<unsigned char>(expanded[1]) >> 6) & 3;
    result.page_height = (read_u16(expanded, 2) >> 0) & 65535;
    result.page_width = (read_u16(expanded, 4) >> 0) & 65535;
    result.first_page_number = (read_u16(expanded, 6) >> 0) & 65535;
    result.top_margin = (read_u16(expanded, 8) >> 0) & 65535;
    result.text_height = (read_u16(expanded, 10) >> 0) & 65535;
    result.left_margin = (read_u16(expanded, 12) >> 0) & 65535;
    result.column_width = (read_u16(expanded, 14) >> 0) & 65535;
    result.running_head_code = (static_cast<unsigned char>(expanded[16]) >> 0) & 15;
    result.mirror_margins = (static_cast<unsigned char>(expanded[16]) >> 4) & 1;
    result.line_numbers = (static_cast<unsigned char>(expanded[16]) >> 5) & 1;
    result.auto_page_number = (static_cast<unsigned char>(expanded[16]) >> 6) & 1;
    result.end_footnotes = (static_cast<unsigned char>(expanded[16]) >> 7) & 1;
    result.columns = (static_cast<unsigned char>(expanded[17]) >> 0) & 255;
    result.header_top = (read_u16(expanded, 18) >> 0) & 65535;
    result.footer_top = (read_u16(expanded, 20) >> 0) & 65535;
    result.column_spacing = (read_u16(expanded, 22) >> 0) & 65535;
    result.gutter = (read_u16(expanded, 24) >> 0) & 65535;
    result.page_number_top = (read_u16(expanded, 26) >> 0) & 65535;
    result.page_number_left = (read_u16(expanded, 28) >> 0) & 65535;
    result.line_number_distance = (read_u16(expanded, 30) >> 0) & 65535;
    result.line_number_increment = (static_cast<unsigned char>(expanded[32]) >> 0) & 255;
    result.header_overlap = (static_cast<unsigned char>(expanded[33]) >> 0) & 1;
    result.footer_overlap = (static_cast<unsigned char>(expanded[33]) >> 1) & 1;
    result.page_number_bottom = (static_cast<unsigned char>(expanded[33]) >> 2) & 1;
    result.page_number_alignment = (static_cast<unsigned char>(expanded[33]) >> 3) & 3;
    if (result.break_kind > 4 || result.page_number_format > 4 || result.line_restart > 2)
        info.not_understood.push_back("Section properties contain an unexplained break or numbering code.");
    return result;
}

// Compress named SEP values by omitting the default suffix, as FSEP requires.
std::string encode_section(const SectionProperties& section) {
    std::string result(34, '\0');
    result[0] = static_cast<char>(static_cast<unsigned char>(result[0]) | (section.styled << 0));
    result[0] = static_cast<char>(static_cast<unsigned char>(result[0]) | (section.style << 1));
    result[1] = static_cast<char>(static_cast<unsigned char>(result[1]) | (section.break_kind << 0));
    result[1] = static_cast<char>(static_cast<unsigned char>(result[1]) | (section.page_number_format << 3));
    result[1] = static_cast<char>(static_cast<unsigned char>(result[1]) | (section.line_restart << 6));
    put16(result, 2, section.page_height);
    put16(result, 4, section.page_width);
    put16(result, 6, section.first_page_number);
    put16(result, 8, section.top_margin);
    put16(result, 10, section.text_height);
    put16(result, 12, section.left_margin);
    put16(result, 14, section.column_width);
    result[16] = static_cast<char>(static_cast<unsigned char>(result[16]) | (section.running_head_code << 0));
    result[16] = static_cast<char>(static_cast<unsigned char>(result[16]) | (section.mirror_margins << 4));
    result[16] = static_cast<char>(static_cast<unsigned char>(result[16]) | (section.line_numbers << 5));
    result[16] = static_cast<char>(static_cast<unsigned char>(result[16]) | (section.auto_page_number << 6));
    result[16] = static_cast<char>(static_cast<unsigned char>(result[16]) | (section.end_footnotes << 7));
    result[17] = static_cast<char>(static_cast<unsigned char>(result[17]) | (section.columns << 0));
    put16(result, 18, section.header_top);
    put16(result, 20, section.footer_top);
    put16(result, 22, section.column_spacing);
    put16(result, 24, section.gutter);
    put16(result, 26, section.page_number_top);
    put16(result, 28, section.page_number_left);
    put16(result, 30, section.line_number_distance);
    result[32] = static_cast<char>(static_cast<unsigned char>(result[32]) | (section.line_number_increment << 0));
    result[33] = static_cast<char>(static_cast<unsigned char>(result[33]) | (section.header_overlap << 0));
    result[33] = static_cast<char>(static_cast<unsigned char>(result[33]) | (section.footer_overlap << 1));
    result[33] = static_cast<char>(static_cast<unsigned char>(result[33]) | (section.page_number_bottom << 2));
    result[33] = static_cast<char>(static_cast<unsigned char>(result[33]) | (section.page_number_alignment << 3));
    // Compare against the expanded default, rather than trimming meaningful zero values.
    const std::string defaults = standard_section();
    if (result == defaults) return {};
    // Word writes the rest even when it is standard; only the line number settings and the last flags are left out.
    constexpr size_t usual_length = 30;
    if (result.compare(usual_length, std::string::npos, defaults, usual_length, std::string::npos) == 0) result.resize(usual_length);
    return result;
}

// A section of the document: where it ends, and its formatting.
struct Section {
    uint32_t section_end;   // the first position after the break that ends it
    SectionProperties format;
};

// Reads the list of sections ("SETB"): a count, a second count that isn't
// needed, then 10 bytes for each section ("SED"):
//   bytes 0-3    where it ends, counted from the start of the text
//   bytes 4-5    not used
//   bytes 6-9    where its formatting ("SEP") is in the file: a length byte,
//                then that many bytes; 0xFFFFFFFF means default properties
//                and is also used in the closing dummy
// Damage here loses the whole section table, never text or its formatting:
// trusting a valid prefix would mislabel sections after a damaged entry.
std::vector<Section> read_sections(std::string_view bytes, WordInfo& info) {
    // Each section descriptor (SED) occupies five 16-bit words.
    constexpr size_t kEntrySize = 10;
    // The final dummy SED has no section properties (fcSep = FFFFFFFF).
    constexpr uint32_t kNoFormat = 0xFFFFFFFF;
    std::vector<Section> sections;
    // Report damage for the later blocking stage while keeping the text readable.
    const auto invalid = [&info]() {
        info.not_understood.push_back("The section table has an unexplained size, position or property record.");
        return std::vector<Section>{};
    };
    const size_t format_start = read_u16(bytes, kBookmarkPageField) * kPageSize;
    const size_t table_at = read_u16(bytes, kSectionTablePageField) * kPageSize;
    const size_t table_end = read_u16(bytes, kBufferTablePageField) * kPageSize;
    const uint32_t text_length = read_u32(bytes, kTextEndField) - kPageSize;
    if (table_at == table_end) return sections;  // pnSetb = pnBftb means no table
    if (format_start < kPageSize + text_length || format_start > table_at ||
        table_end > bytes.size() || table_at > table_end || table_end - table_at < 4) return invalid();
    // SETB starts with csed and csedMax (two words); csed includes the dummy.
    const size_t section_count = read_u16(bytes, table_at);
    if (section_count < 2 || section_count > (table_end - table_at - 4) / kEntrySize) return invalid();
    // Padding may finish the last page, but extra table pages are unexplained.
    if ((table_at + 4 + section_count * kEntrySize + kPageSize - 1) / kPageSize * kPageSize != table_end)
        return invalid();
    uint32_t previous_end = 0;
    for (size_t section_index = 0; section_index < section_count; ++section_index) {
        const size_t entry_at = table_at + 4 + section_index * kEntrySize;
        const uint32_t section_end = read_u32(bytes, entry_at);  // cp: relative to text, not the file
        const uint32_t format_at = read_u32(bytes, entry_at + 6);  // fcSep: SED's fourth word
        if (section_end <= previous_end && !(section_index == 0 && section_end == 0)) return invalid();
        if (section_index + 1 == section_count) {
            // Samples put the dummy after the implicit final paragraph mark.
            if (format_at != kNoFormat || section_end != text_length + 1) return invalid();
            break;
        }
        if (section_end > text_length) return invalid();
        if (format_at == kNoFormat) {
            sections.push_back({section_end + static_cast<uint32_t>(kPageSize), SectionProperties{}});
            previous_end = section_end;
            continue;
        }
        if (format_at < format_start || format_at >= table_at) return invalid();
        // An interior section must end at a form feed, not at an arbitrary
        // character. A final section may instead end with the document itself.
        if (section_end == 0 && section_end < text_length) return invalid();
        if (section_end < text_length && bytes[kPageSize + section_end - 1] != kPageBreak) return invalid();
        const size_t length = static_cast<unsigned char>(bytes[format_at]);  // SEP cch excludes itself
        if (length == 0 || length > table_at - format_at - 1) return invalid();
        sections.push_back({section_end + static_cast<uint32_t>(kPageSize),
                            decode_section(bytes.substr(format_at + 1, length), info)});
        previous_end = section_end;
    }
    return sections;
}

// MS 1989 "PHE", after the runs on a page of paragraph formats: lines, column width and line height.
// Word writes all zeros for a height it hasn't worked out, and so do we.
constexpr size_t kParagraphHeightSize = 6;

// Adds formatting pages holding `runs` to the end of `output`, in the layout
// read_format_pages describes. Runs fill a page from the top and formatting
// from the bottom, until they meet; identical formatting is stored once per
// page.
void write_format_pages(std::string& output, const std::vector<Run>& runs, uint32_t page_text_start, size_t height_size) {
    size_t run_index = 0;
    do {
        std::string page(kPageSize, static_cast<char>(0xDC));
        put32(page, 0, page_text_start);
        std::vector<std::pair<FormatBytes, size_t>> stored_formats;   // each with its offset
        size_t run_count = 0;
        size_t next_run_at = 4;       // moves down the page
        size_t formats_start = 127;   // moves up the page
        while (run_index < runs.size()) {
            Run run = runs[run_index];
            // Without them Word would take whatever follows for a position.
            if (run.format.size() >= kPositionedLength && run.format.size() < kPositionedSize)
                run.format.append(kStandardPosition.substr(run.format.size() - kPositionedLength));
            size_t format_offset = 0xFFFF;
            size_t space_needed = 6 + height_size;
            auto found = std::find_if(stored_formats.begin(), stored_formats.end(),
                                      [&](const auto& stored) { return stored.first == run.format; });
            if (!run.format.empty() && found == stored_formats.end()) space_needed += 1 + run.format.size();
            if (next_run_at + run_count * height_size + space_needed > formats_start) break;
            if (!run.format.empty()) {
                if (found != stored_formats.end()) {
                    format_offset = found->second;
                } else {
                    formats_start -= 1 + run.format.size();
                    page[formats_start] = static_cast<char>(run.format.size() == kPositionedSize ? kPositionedLength : run.format.size());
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
        page.replace(next_run_at, run_count * height_size, run_count * height_size, '\0');
        page[127] = static_cast<char>(run_count);
        output += page;
    } while (run_index < runs.size());
}

// Decode the FIB names and document options into values, without retaining its bytes.
void read_header_values(std::string_view bytes, WordInfo& info) {
    // Decode names rather than retaining the header or its padding.
    info = WordInfo();
    const auto style_name = bytes.substr(kStyleSheet, kStyleSheetEnd - kStyleSheet);
    info.style_sheet_name = std::string(style_name.substr(0, style_name.find('\0')));
    if (style_name.find('\0') == std::string_view::npos)
        info.not_understood.push_back("The style sheet name has no terminating zero.");
    const auto printer_name = bytes.substr(kPrinterField, kPrinterEnd - kPrinterField);
    info.printer_name = std::string(printer_name.substr(0, printer_name.find('\0')));
    // MS 1989 defines versions 0, 3 and 4; Word 5.5 samples establish 7.
    const unsigned version = static_cast<unsigned char>(bytes[kVersionField]);
    if (version != 0 && version != 3 && version != 4 && version != 7)
        info.not_understood.push_back("The document uses an unexplained Word format version.");
    info.code_page = read_u16(bytes, kCodePageField);
    if (info.code_page != 0 && info.code_page != 437 && info.code_page != 850)
        info.not_understood.push_back("The document uses an unsupported code page.");
    // MS 1989 FIB: these pointers belong only to incremental saves.
    for (size_t offset = 6; offset < 14; offset += 2)
        if (read_u16(bytes, offset))
            info.not_understood.push_back("The header contains an incremental-save pointer.");
    if (read_u16(bytes, 122))
        info.not_understood.push_back("The header contains an autosave filename table.");
    if (read_u16(bytes, kToolField) != kWordTool)
        info.not_understood.push_back("The header has an unknown file signature.");
    if ((static_cast<unsigned char>(bytes[kAutosaveFlags]) & 0xFC) != 0)
        info.not_understood.push_back("The header contains unexplained autosave flag bits.");
    info.was_formatted = (static_cast<unsigned char>(bytes[kAutosaveFlags]) & 1) != 0;
    // MS 1989 DOP: the low nine bits carry the named pagination options.
    const uint16_t options = read_u16(bytes, kDocumentOptions);
    info.mark_revisions = (options & 1) != 0;
    info.revision_text = (options >> 1) & 7;
    info.revision_bar = (options >> 4) & 3;
    info.widow_control = (options & 0x40) != 0;
    info.print_hidden = (options & 0x80) != 0;
    info.print_outline = (options & 0x100) != 0;
    info.printer_checksum = read_u16(bytes, kDocumentOptions + 2);
    info.default_tab_width = read_u16(bytes, kDocumentOptions + 4);
    info.style_checksum = read_u16(bytes, kDocumentOptions + 6);
    if (info.revision_text == 4 || info.revision_text == 5 || info.revision_text == 7)
        info.not_understood.push_back("Document options use an unexplained revision display code.");
    if (options & 0xFE00) info.not_understood.push_back("Document options contain unexplained reserved bits.");
}

// Read the summary offsets, strings, dates and recorded text length.
void read_summary(std::string_view bytes, WordInfo& info) {
    const size_t summary_at = read_u16(bytes, kSummaryPageField) * kPageSize;
    const size_t summary_end = read_u16(bytes, kPageCountField) * kPageSize;
    info.has_summary = summary_at != summary_end;
    if (info.has_summary) {
        if (summary_at > summary_end || summary_at > bytes.size() || bytes.size() - summary_at < 20 || summary_end > bytes.size()) {
            info.not_understood.push_back("Summary information has an invalid size.");
        } else {
            // Nine offsets, then Word 5.5's centuries of the two dates (proven by MIXED.DOC).
            info.revision_century = static_cast<unsigned char>(bytes[summary_at + 18]);
            info.creation_century = static_cast<unsigned char>(bytes[summary_at + 19]);
            std::string* fields[] = {&info.title, &info.author, &info.operator_name, &info.keywords,
                                    &info.comments, &info.summary_version, &info.revision_date, &info.creation_date};
            for (size_t field = 0; field < 9; ++field) {
                const size_t value_at = summary_at + read_u16(bytes, summary_at + field * 2);
                const size_t width = field == 8 ? 4 : (field >= 6 ? 8 : 0);
                if (value_at < summary_at + 20 || value_at > summary_end || width > summary_end - value_at) {
                    info.not_understood.push_back("A summary field has an invalid offset or size.");
                    continue;
                }
                if (field == 8) info.summary_text_length = read_u32(bytes, value_at);
                else if (field >= 6) *fields[field] = std::string(bytes.substr(value_at, width));
                else {
                    // MS 1989 summary capacities exclude the terminating zero.
                    constexpr size_t limits[] = {40, 40, 40, 80, 220, 10};
                    const size_t terminator = bytes.find('\0', value_at);
                    if (terminator >= summary_end) info.not_understood.push_back("A summary string has no terminator.");
                    else {
                        *fields[field] = std::string(bytes.substr(value_at, terminator - value_at));
                        if (fields[field]->size() > limits[field])
                            info.not_understood.push_back("A summary string exceeds its documented size.");
                    }
                }
            }
        }
    }
}

// Report property prefixes whose sizes or reserved bits are unexplained.
void check_format_properties(const std::vector<Run>& char_runs,
                             const std::vector<Run>& para_runs, WordInfo& info) {
    // CHP and PAP may remain prefixes, but reserved bits and oversized records must be reported.
    for (const auto& run : char_runs) {
        const auto& prefix = run.format;
        if (prefix.size() > 8 || (prefix.size() > 4 && prefix[4] != 0) ||
            (prefix.size() > 6 && (static_cast<unsigned char>(prefix[6]) & 0xF8)) ||
            (prefix.size() > 7 && prefix[7] != 0))
            info.not_understood.push_back("Character properties contain an unexplained size or reserved bits.");
    }
    for (const auto& run : para_runs) {
        const auto& prefix = run.format;
        if (prefix.size() > 108 ||
            (prefix.size() > 1 && (static_cast<unsigned char>(prefix[1]) & 0xC0)) ||
            (prefix.size() > 2 && (static_cast<unsigned char>(prefix[2]) & 0x80)) ||
            (prefix.size() > 17 && (static_cast<unsigned char>(prefix[17]) & 0x80)) ||
            (prefix.size() > 18 && (static_cast<unsigned char>(prefix[18]) & 0x80)) ||
            (prefix.size() > 19 && (static_cast<unsigned char>(prefix[19]) & 0x80)))
            info.not_understood.push_back("Paragraph properties contain an unexplained size or reserved bits.");
    }
}

// Turns Word's character positions ("CP", counted from the start of the text) into places in the
// paragraphs. Only the start of each paragraph is kept: a place for every letter would take more
// memory than the text itself.
class TextPlaces {
public:
    TextPlaces(const std::vector<StoredParagraph>& paragraphs, const std::vector<uint32_t>& starts, uint32_t text_length)
        : paragraphs_(paragraphs), starts_(starts), text_length_(text_length) {}
    // Nothing for a place outside the text or between the two characters that end a paragraph.
    std::optional<Position> at(uint32_t cp) const {
        if (cp > text_length_ + 1) return {};
        cp = std::min(cp, text_length_); // The implicit last paragraph mark comes after the text.
        const auto after = std::upper_bound(starts_.begin(), starts_.end(), cp);
        const size_t paragraph = static_cast<size_t>(after - starts_.begin()) - 1;
        const size_t offset = cp - starts_[paragraph];
        if (offset > paragraphs_[paragraph].text.size()) return {};
        return Position{paragraph, offset};
    }
    // Tables close with the end of the text, before or after that last mark.
    bool closes(uint32_t cp) const { return cp == text_length_ || cp == text_length_ + 1; }
    uint32_t text_length() const { return text_length_; }

private:
    const std::vector<StoredParagraph>& paragraphs_;
    const std::vector<uint32_t>& starts_; // CP of each paragraph's first character, ascending from 0.
    uint32_t text_length_;
};

// Decode text-linked tables only after validating their complete structure.
void read_anchors(std::string_view bytes, std::vector<StoredParagraph>& paragraphs,
                  const TextPlaces& places, WordInfo& info) {
    // Stage all anchors so a damaged table cannot leave half a link behind.
    std::vector<std::pair<size_t, Anchor>> staged;
    const auto accept = [&] {
        for (auto& [paragraph, anchor] : staged) paragraphs[paragraph].anchors.push_back(std::move(anchor));
        staged.clear();
    };
    const auto place = [&](uint32_t cp, Anchor anchor) {
        const auto position = places.at(cp);
        if (!position) throw std::runtime_error("A text table points outside text or into a paragraph mark.");
        anchor.offset = position->offset;
        if (anchor.kind == Anchor::NoteText && position->offset != 0)
            throw std::runtime_error("A note does not begin at a paragraph boundary.");
        staged.emplace_back(position->paragraph, std::move(anchor));
    };
    try {
        const size_t first = read_u16(bytes, kFootnotePageField) * kPageSize;
        const size_t limit = read_u16(bytes, kBookmarkPageField) * kPageSize;
        if (first != limit) {
            if (first > limit || limit > bytes.size() || limit - first < 4)
                throw std::runtime_error("The footnote table is damaged.");
            const size_t count = read_u16(bytes, first);
            if (count < 2 || count > (limit - first - 4) / 8)
                throw std::runtime_error("The footnote table has an invalid size.");
            // FNTB has a four-byte header and eight bytes per reference pair.
            if ((first + 4 + count * 8 + kPageSize - 1) / kPageSize * kPageSize != limit)
                throw std::runtime_error("The footnote table occupies an unexpected number of pages.");
            uint32_t previous_ref = 0;
            uint32_t previous_text = 0;
            for (size_t index = 0; index < count; ++index) {
                const uint32_t reference = read_u32(bytes, first + 4 + index * 8);
                const uint32_t text = read_u32(bytes, first + 8 + index * 8);
                if (index && (reference <= previous_ref || text <= previous_text))
                    throw std::runtime_error("Footnote references and texts are not in text order.");
                previous_ref = reference;
                previous_text = text;
                if (index + 1 == count) {
                    if (!places.closes(reference) || text != places.text_length())
                        throw std::runtime_error("The footnote table has an invalid closing entry.");
                    break;
                }
                if (reference >= read_u32(bytes, first + 8))
                    throw std::runtime_error("A note reference lies outside the body text.");
                Anchor anchor;
                anchor.kind = Anchor::NoteReference;
                place(reference, anchor);
                anchor.kind = Anchor::NoteText;
                place(text, anchor);
            }
        }
        accept();
    } catch (const std::runtime_error& error) { info.not_understood.push_back(error.what()); }
    staged.clear();
    try {
        size_t cursor = read_u16(bytes, kBookmarkPageField) * kPageSize;
        const size_t limit = read_u16(bytes, 120) * kPageSize;
        if (cursor == limit || limit == 0) return;
        const auto require = [&](size_t length) {
            if (cursor > limit || limit > bytes.size() || length > limit - cursor)
                throw std::runtime_error("The bookmark and sequence block is damaged.");
        };
        require(2);
        const unsigned flags = read_u16(bytes, cursor);
        cursor += 2;
        if (flags & ~15U) throw std::runtime_error("The bookmark block has unknown flags.");
        // PLCF positions and four-byte descriptors are decoded separately.
        struct Table {
            std::vector<uint32_t> cps; // Positions, excluding the closing CP.
            std::vector<std::pair<unsigned, unsigned>> items; // Name and associated descriptor.
        };
        const auto table = [&](size_t width) {
            require(4);
            const size_t count = read_u16(bytes, cursor);
            if (read_u16(bytes, cursor + 2) != width)
                throw std::runtime_error("A bookmark or sequence table has an invalid item size.");
            require(8 + count * (4 + width));
            Table result;
            for (size_t index = 0; index < count; ++index) {
                result.cps.push_back(read_u32(bytes, cursor + 4 + index * 4));
                if (index && result.cps[index] < result.cps[index - 1])
                    throw std::runtime_error("Bookmark or sequence positions are out of order.");
                if (width) {
                    const size_t item = cursor + 8 + count * 4 + index * width;
                    result.items.emplace_back(read_u16(bytes, item), read_u16(bytes, item + 2));
                }
            }
            const uint32_t closing = read_u32(bytes, cursor + 4 + count * 4);
            if (!places.closes(closing))
                throw std::runtime_error("A bookmark or sequence table has an invalid closing position.");
            cursor += 8 + count * (4 + width);
            return result;
        };
        Table starts, ends, sequences, references;
        if (flags & 1) { starts = table(4); ends = table(0); }
        if (flags & 2) sequences = table(4);
        if (flags & 4) references = table(4);
        std::vector<std::string> names(1);
        if (flags & 8) {
            require(2);
            const size_t count = read_u16(bytes, cursor);
            cursor += 2;
            if (!count) throw std::runtime_error("The name table has an invalid count.");
            for (size_t index = 1; index < count; ++index) {
                require(1);
                const size_t length = static_cast<unsigned char>(bytes[cursor++]);
                require(length);
                names.emplace_back(bytes.substr(cursor, length));
                cursor += length;
            }
        }
        const auto name = [&](unsigned index) -> std::string {
            if (!index || index >= names.size()) throw std::runtime_error("A text table refers to a missing name.");
            return names[index];
        };
        if (starts.cps.size() != ends.cps.size()) throw std::runtime_error("Bookmark ends are missing.");
        for (size_t index = 0; index < starts.cps.size(); ++index) {
            Anchor anchor;
            anchor.name = name(starts.items[index].first);
            const size_t ending = starts.items[index].second;
            if (ending >= ends.cps.size()) throw std::runtime_error("A bookmark end index is invalid.");
            place(starts.cps[index], anchor);
            anchor.kind = Anchor::BookmarkEnd;
            place(ends.cps[ending], anchor);
        }
        for (size_t index = 0; index < sequences.cps.size(); ++index) {
            Anchor anchor;
            anchor.kind = Anchor::SequenceMark;
            anchor.name = name(sequences.items[index].first);
            anchor.value = sequences.items[index].second & 8191;
            anchor.action = sequences.items[index].second >> 13;
            if (anchor.action > 2)
                throw std::runtime_error("A sequence uses an unexplained action code.");
            place(sequences.cps[index], anchor);
        }
        for (size_t index = 0; index < references.cps.size(); ++index) {
            Anchor anchor;
            anchor.kind = Anchor::SequenceReference;
            anchor.name = name(references.items[index].first);
            anchor.bookmark_name = name(references.items[index].second);
            place(references.cps[index], anchor);
        }
        // The remaining bytes of the last bookmark page are only padding.
        if ((cursor + kPageSize - 1) / kPageSize * kPageSize != limit)
            throw std::runtime_error("The bookmark block occupies an unexpected number of pages.");
        accept();
    } catch (const std::runtime_error& error) { info.not_understood.push_back(error.what()); }
}

// The paragraph where the notes begin, or the end: everything before it is the document's own text.
template <class HasNoteText> size_t end_of_main_text(size_t paragraphs, const HasNoteText& has_note_text) {
    for (size_t paragraph = 0; paragraph < paragraphs; ++paragraph)
        if (has_note_text(paragraph)) return paragraph;
    return paragraphs;
}

bool holds_note_text(const std::vector<Anchor>& anchors) {
    return std::any_of(anchors.begin(), anchors.end(), [](const Anchor& anchor) { return anchor.kind == Anchor::NoteText; });
}

// Rebuild FNTB, bookmark PLCFs and STTB names from current paragraph places.
void write_anchors(std::string& output, const Document& document, size_t text_length) {
    // Each kind is collected in CP order, independent of paragraph vector order.
    std::vector<std::pair<uint32_t, Anchor>> kinds[6];
    uint32_t cp = 0;
    const size_t main_end = end_of_main_text(document.size(), [&](size_t paragraph) { return holds_note_text(document.anchors(paragraph)); });
    for (size_t paragraph = 0; paragraph < document.size(); ++paragraph) {
        for (const auto& anchor : document.anchors(paragraph))
            kinds[anchor.kind].emplace_back(cp + static_cast<uint32_t>(anchor.offset), anchor);
        cp += static_cast<uint32_t>(document[paragraph].size());
        // The closing break and the empty paragraph behind it stand between the text and its notes.
        if (document.has_final_section && paragraph + 1 == main_end) cp += 3;
        else if (paragraph + 1 < document.size() &&
            (document[paragraph].empty() || !is_break(document[paragraph].back()))) cp += 2;
    }
    for (auto& kind : kinds)
        std::stable_sort(kind.begin(), kind.end(), [](const auto& left, const auto& right) {
            return left.first < right.first;
        });
    const auto word = [&](unsigned value) {
        const size_t at = output.size();
        output.resize(at + 2);
        put16(output, at, static_cast<uint16_t>(value));
    };
    const auto position = [&](uint32_t value) {
        const size_t at = output.size();
        output.resize(at + 4);
        put32(output, at, value);
    };
    const auto pad = [&] { output.resize((output.size() + 127) / 128 * 128, static_cast<char>(0xDC)); };
    put16(output, kFootnotePageField, static_cast<uint16_t>(output.size() / kPageSize));
    const auto& notes = kinds[Anchor::NoteReference];
    const auto& texts = kinds[Anchor::NoteText];
    if (notes.size() != texts.size()) throw std::runtime_error("Note references and note texts do not match.");
    if (!notes.empty()) {
        word(static_cast<unsigned>(notes.size() + 1));
        word(static_cast<unsigned>(notes.size() + 1));
        for (size_t index = 0; index < notes.size(); ++index) {
            position(notes[index].first);
            position(texts[index].first);
        }
        position(static_cast<uint32_t>(text_length));
        position(static_cast<uint32_t>(text_length));
        pad();
    }
    put16(output, kBookmarkPageField, static_cast<uint16_t>(output.size() / kPageSize));
    std::vector<std::string> names;
    const auto name_index = [&](const std::string& name) {
        auto found = std::find(names.begin(), names.end(), name);
        if (found == names.end()) { names.push_back(name); return names.size(); }
        return static_cast<size_t>(found - names.begin()) + 1;
    };
    const unsigned flags = (!kinds[0].empty() ? 9U : 0U) | (!kinds[4].empty() ? 10U : 0U) |
                           (!kinds[5].empty() ? 12U : 0U);
    if (flags) {
        word(flags);
        for (const unsigned kind : {0U, 1U, 4U, 5U}) {
            if (kind == 1 ? !(flags & 1) : kinds[kind].empty()) continue;
            const auto& entries = kinds[kind];
            word(static_cast<unsigned>(entries.size()));
            word(kind == 1 ? 0 : 4);
            for (const auto& entry : entries) position(entry.first);
            position(static_cast<uint32_t>(text_length + 1));
            if (kind == 1) continue;
            for (const auto& entry : entries) {
                word(static_cast<unsigned>(name_index(entry.second.name)));
                if (kind == 0) {
                    const auto& ends = kinds[1];
                    const auto found = std::find_if(ends.begin(), ends.end(), [&](const auto& end) {
                        return end.second.name == entry.second.name;
                    });
                    if (found == ends.end()) throw std::runtime_error("A bookmark has no end.");
                    word(static_cast<unsigned>(found - ends.begin()));
                } else if (kind == 4) word(entry.second.value | (entry.second.action << 13));
                else word(static_cast<unsigned>(name_index(entry.second.bookmark_name)));
            }
        }
        word(static_cast<unsigned>(names.size() + 1));
        for (const auto& name : names) {
            if (name.size() > 255) throw std::runtime_error("A bookmark or sequence name is too long.");
            output.push_back(static_cast<char>(name.size()));
            output += name;
        }
        pad();
    }
    put16(output, 120, static_cast<uint16_t>(output.size() / kPageSize));
}

// Word ends its last section with a break too, and an empty paragraph after it. Taking that break
// out of the text lets the user go on typing at the end in the same section. Saving puts it back.
// Returns the empty paragraph taken out, or nothing when the text doesn't end that way.
std::optional<StoredParagraph> take_closing_break(std::vector<StoredParagraph>& paragraphs) {
    const size_t main_end = end_of_main_text(paragraphs.size(), [&](size_t paragraph) { return holds_note_text(paragraphs[paragraph].anchors); });
    if (main_end < 2) return {};
    const auto& after = paragraphs[main_end - 1];
    auto& last = paragraphs[main_end - 2];
    if (!after.text.empty() || !after.anchors.empty() || last.text.empty() || !is_section_break(last.text.back())) return {};
    for (const auto& anchor : last.anchors)
        if (anchor.offset >= last.text.size()) return {}; // Something marks the place behind the break: keep it.
    StoredParagraph taken = after;
    last.mark_format_id = last.char_format_ids.back(); // Kept as the format of the paragraph's mark, which it was.
    last.char_format_ids.pop_back();
    last.text.pop_back();
    paragraphs.erase(paragraphs.begin() + static_cast<std::ptrdiff_t>(main_end - 1));
    return taken;
}

// The different formats of a file, each kept once, and which of them every run has. Runs come in
// the order of the text, so asking for places in that order finds each run at once.
class FormatNumbers {
public:
    explicit FormatNumbers(const std::vector<Run>& runs) : runs_(runs) {}
    // The number of the format at a file position no earlier than the one asked for before.
    uint32_t at(uint32_t file_position) {
        while (next_ < runs_.size() && runs_[next_].run_end <= file_position) { ++next_; known_ = false; }
        if (next_ == runs_.size()) return 0; // Past the last run: default formatting.
        if (!known_) {
            const auto found = std::find(formats_.begin(), formats_.end(), runs_[next_].format);
            number_ = static_cast<uint32_t>(found - formats_.begin());
            if (found == formats_.end()) formats_.push_back(runs_[next_].format);
            known_ = true;
        }
        return number_;
    }
    // The numbers of `count` places from file_position on, a whole run at a time.
    std::vector<uint32_t> stretch(uint32_t file_position, uint32_t count) {
        const uint32_t end = file_position + count;
        std::vector<uint32_t> numbers(count, at(file_position));
        const uint32_t first = file_position;
        while (next_ < runs_.size() && runs_[next_].run_end < end) {
            file_position = runs_[next_].run_end;
            std::fill(numbers.begin() + static_cast<std::ptrdiff_t>(file_position - first), numbers.end(), at(file_position));
        }
        return numbers;
    }
    std::vector<FormatBytes>& formats() { return formats_; }

private:
    const std::vector<Run>& runs_;
    std::vector<FormatBytes> formats_{FormatBytes()}; // Number 0 is the default, as in Document.
    size_t next_ = 0;
    uint32_t number_ = 0;
    bool known_ = false; // Whether number_ belongs to run next_.
};

// Decode text and attach its character, paragraph and section properties.
Document read_document_text(std::string_view bytes, uint32_t text_end, const std::vector<Run>& char_runs,
                            const std::vector<Run>& para_runs, WordInfo& info) {
    const auto sections = read_sections(bytes, info);
    std::vector<SectionProperties> section_formats;

    // Paragraphs end after CR LF or after a page/section break (FF). The
    // last paragraph's mark isn't stored: in Word's own files its run ends at
    // text_end + 1, one past the text.
    std::vector<StoredParagraph> paragraphs;
    std::vector<uint32_t> starts{0}; // Where each paragraph begins, see TextPlaces.
    FormatNumbers char_numbers(char_runs), para_numbers(para_runs);
    std::array<char32_t, 256> characters; // Of every byte, in this file's code page.
    for (size_t byte = 0; byte < characters.size(); ++byte) characters[byte] = decode_byte(static_cast<unsigned char>(byte), info.code_page);

    // A paragraph at a time: a 386 reads a long file several times faster than letter by letter.
    for (uint32_t first = kPageSize;;) {
        uint32_t last = first; // Where the paragraph's text ends.
        const char* const text = bytes.data();
        while (true) {
            // Page break and CR are neighbours, 12 and 13: one comparison passes over all other letters.
            while (last < text_end && static_cast<unsigned char>(text[last] - 12) > 1) ++last;
            if (last == text_end || text[last] != '\r' || (last + 1 < text_end && text[last + 1] == '\n')) break;
            ++last; // A CR on its own is a letter like any other.
        }
        const bool page_break = last < text_end && bytes[last] == static_cast<char>(kPageBreak);
        const bool closing_mark = last == text_end; // The last paragraph has no stored mark.
        if (page_break) ++last; // The break is the last character of its paragraph.
        StoredParagraph paragraph;
        paragraph.text.resize(last - first);
        const char* source = text + first;
        for (char32_t& character : paragraph.text) character = characters[static_cast<unsigned char>(*source++)];
        if (last > first) paragraph.char_format_ids = char_numbers.stretch(first, last - first);
        if (page_break) {
            // It is a section break if a section ends right after it.
            const auto section = std::find_if(sections.begin(), sections.end(), [&](const Section& candidate) { return candidate.section_end == last; });
            if (section != sections.end()) {
                paragraph.text.back() = kFirstSectionBreak + static_cast<char32_t>(section_formats.size());
                section_formats.push_back(section->format);
            }
        }
        // The formatting of a paragraph is that of its mark: the LF, the break, or what follows the text.
        const bool stored_mark = !page_break && !closing_mark;
        if (stored_mark) paragraph.mark_format_id = char_numbers.at(last);
        paragraph.para_format_id = para_numbers.at(page_break ? last - 1 : stored_mark ? last + 1 : text_end);
        paragraphs.push_back(std::move(paragraph));
        if (closing_mark) break;
        first = stored_mark ? last + 2 : last;
        starts.push_back(first - static_cast<uint32_t>(kPageSize));
    }
    read_anchors(bytes, paragraphs, TextPlaces(paragraphs, starts, text_end - static_cast<uint32_t>(kPageSize)), info);
    // A note's final CR LF closes its last paragraph; it does not start another one.
    bool has_notes = read_u16(bytes, kFootnotePageField) != read_u16(bytes, kBookmarkPageField);
    for (const auto& paragraph : paragraphs)
        for (const auto& anchor : paragraph.anchors) has_notes = has_notes || anchor.kind == Anchor::NoteText;
    if (has_notes && paragraphs.size() > 1 && paragraphs.back().text.empty() &&
        paragraphs.back().anchors.empty() && text_end >= kPageSize + 2 && bytes[text_end - 2] == '\r' &&
        bytes[text_end - 1] == '\n') paragraphs.pop_back();
    const auto closing = take_closing_break(paragraphs);
    FormatBytes closing_mark, closing_format;
    if (closing) {
        closing_mark = char_numbers.formats()[closing->mark_format_id];
        closing_format = para_numbers.formats()[closing->para_format_id];
    }
    Document document(std::move(paragraphs), std::move(char_numbers.formats()), std::move(para_numbers.formats()));
    document.has_section_table = read_u16(bytes, kSectionTablePageField) != read_u16(bytes, kBufferTablePageField);
    if (!sections.empty() && sections.back().section_end == text_end &&
        (text_end == kPageSize || bytes[text_end - 1] != kPageBreak))
    {
        document.final_section = sections.back().format;
        document.has_final_section = true;
    }
    if (closing) {
        // Section breaks are numbered in the order of the text, so the closing one is the last.
        document.final_section = section_formats.back();
        section_formats.pop_back();
        document.has_final_section = true;
        document.closing_mark_format = std::move(closing_mark);
        document.closing_para_format = std::move(closing_format);
    }
    if (!section_formats.empty()) document.set_section_formats(std::move(section_formats)); // Goes through all of the text again.
    return document;
}

// Build a fresh FIB from named values; table pointers are filled after writing their parts.
std::string write_header_values(const WordInfo& info, uint32_t text_end) {
    // Rebuild the FIB from values. No imported header bytes survive opening.
    if (info.style_sheet_name.size() >= kStyleSheetEnd - kStyleSheet ||
        info.printer_name.size() > kPrinterEnd - kPrinterField) {
        throw std::runtime_error("Word header name is too long to save");
    }
    std::string output(kPageSize, '\0');
    put16(output, kIdentField, kWordIdent);
    put16(output, kToolField, kWordTool);
    output[kVersionField] = static_cast<char>(kWriterVersion);
    put16(output, kCodePageField, static_cast<uint16_t>(info.code_page));
    output.replace(kStyleSheet, info.style_sheet_name.size(), info.style_sheet_name);
    output.replace(kPrinterField, info.printer_name.size(), info.printer_name);
    output[kAutosaveFlags] = info.was_formatted ? 1 : 0;
    // Assemble DOP fields in the order defined by MS 1989; reserved bits stay zero.
    const uint16_t options = static_cast<uint16_t>(info.mark_revisions |
        (info.revision_text << 1) | (info.revision_bar << 4) |
        (info.widow_control << 6) | (info.print_hidden << 7) | (info.print_outline << 8));
    put16(output, kDocumentOptions, options);
    put16(output, kDocumentOptions + 2, info.printer_checksum);
    put16(output, kDocumentOptions + 4, info.default_tab_width);
    put16(output, kDocumentOptions + 6, info.style_checksum);
    put32(output, kTextEndField, text_end);

    return output;
}

// Write FSEP records and their SETB descriptors, including the final dummy.
size_t write_sections(std::string& output, const std::vector<Section>& sections, size_t text_length) {
    std::vector<uint32_t> property_offsets; // fcSep values for the reconstructed SEDFs.
    for (const auto& section : sections) {
        const std::string prefix = encode_section(section.format);
        if (prefix.empty()) property_offsets.push_back(0xFFFFFFFF);
        else {
            property_offsets.push_back(static_cast<uint32_t>(output.size()));
            output.push_back(static_cast<char>(prefix.size()));
            output += prefix;
        }
    }
    output.resize((output.size() + 127) / 128 * 128, static_cast<char>(0xDC));
    const size_t section_page = output.size() / kPageSize;
    if (!sections.empty()) {
        // TB's item count is a 16-bit word and includes the closing dummy.
        if (sections.size() >= 0xFFFF) throw std::runtime_error("Too many sections to save");
        const size_t table_at = output.size();
        output.resize(table_at + 4 + (sections.size() + 1) * 10, '\0');
        put16(output, table_at, static_cast<uint16_t>(sections.size() + 1));
        put16(output, table_at + 2, static_cast<uint16_t>(sections.size() + 1));
        for (size_t index = 0; index <= sections.size(); ++index) {
            const size_t entry_at = table_at + 4 + index * 10;
            const bool dummy = index == sections.size();
            put32(output, entry_at, dummy ? static_cast<uint32_t>(text_length + 1) : sections[index].section_end);
            put32(output, entry_at + 6, dummy ? 0xFFFFFFFF : property_offsets[index]);
        }
        output.resize((output.size() + 127) / 128 * 128, static_cast<char>(0xDC));
    }
    return section_page;
}

// Rebuild summary fields and recompute lcchDoc from the serialized text.
void write_summary(std::string& output, const WordInfo& info, size_t text_length) {
    if (info.has_summary) {
        const size_t summary_at = output.size();
        output.resize(summary_at + 20, '\0'); // Nine offsets and the two centuries.
        output[summary_at + 18] = static_cast<char>(info.revision_century);
        output[summary_at + 19] = static_cast<char>(info.creation_century);
        const std::string* fields[] = {&info.title, &info.author, &info.operator_name, &info.keywords,
                                      &info.comments, &info.summary_version, &info.revision_date, &info.creation_date};
        for (size_t field = 0; field < 9; ++field) {
            if (output.size() - summary_at > 0xFFFF) throw std::runtime_error("Summary too large to save");
            put16(output, summary_at + field * 2, static_cast<uint16_t>(output.size() - summary_at));
            if (field == 8) {
                const size_t length_at = output.size();
                output.resize(length_at + 4);
                put32(output, length_at, static_cast<uint32_t>(text_length));
            } else if (field >= 6) {
                if (fields[field]->size() > 8) throw std::runtime_error("Summary date exceeds eight characters");
                std::string date = *fields[field];
                date.resize(8, ' '); // Dates are fixed eight-character fields, not ASCIIZ strings.
                output += date;
            } else {
                if (fields[field]->find('\0') != std::string::npos)
                    throw std::runtime_error("Summary text contains an embedded terminator");
                output += *fields[field];
                output.push_back('\0');
            }
        }
        output.resize((output.size() + 127) / 128 * 128, static_cast<char>(0xDC));
    }
}

// Text and property runs reconstructed from the document for writing.
struct EncodedText {
    std::string text; // Encoded document text, without page padding.
    std::vector<Run> char_runs; // CHP runs with file-relative limits.
    std::vector<Run> para_runs; // PAP runs, including the implicit final paragraph mark.
    std::vector<Section> sections; // SETB limits derived from section breaks in the text.
};

// Encode the current text and derive all formatting runs from its paragraphs.
EncodedText encode_document_text(const Document& document, int code_page, size_t& unencodable) {
    unencodable = 0;

    // Text and the runs of character and paragraph formatting.
    EncodedText encoded;
    auto& text = encoded.text;
    auto& char_runs = encoded.char_runs;
    auto& para_runs = encoded.para_runs;
    auto& sections = encoded.sections;
    auto add_char = [&](unsigned char byte, const FormatBytes& format) {
        text.push_back(static_cast<char>(byte));
        uint32_t run_end = static_cast<uint32_t>(kPageSize + text.size());
        if (!char_runs.empty() && char_runs.back().format == format) char_runs.back().run_end = run_end;
        else char_runs.push_back({run_end, format});
    };
    bool has_notes = false; // Notes require a stored final CR LF.
    const size_t main_end = end_of_main_text(document.size(), [&](size_t paragraph) { return holds_note_text(document.anchors(paragraph)); });
    has_notes = main_end < document.size();
    for (size_t paragraph_index = 0; paragraph_index < document.size(); ++paragraph_index) {
        const auto& paragraph_text = document[paragraph_index];
        const bool is_last = paragraph_index + 1 == document.size();
        for (size_t char_index = 0; char_index < paragraph_text.size(); ++char_index) {
            auto encoded_byte = encode_char(stored_char(paragraph_text[char_index]), code_page);
            if (!encoded_byte) ++unencodable;
            add_char(encoded_byte.value_or('?'), document.char_format(paragraph_index, char_index));
            if (is_section_break(paragraph_text[char_index]))
                sections.push_back({static_cast<uint32_t>(text.size()),
                                    document.section_format(paragraph_text[char_index])});
            // A break always ends a paragraph in Word, even one typed mid-paragraph.
            if (is_break(paragraph_text[char_index]))
                para_runs.push_back({static_cast<uint32_t>(kPageSize + text.size()), document.para_format(paragraph_index)});
        }
        if (document.has_final_section && paragraph_index + 1 == main_end) {
            // Word 5.5 forgets the settings of a section that has no break at its end.
            add_char(kPageBreak, document.mark_format(paragraph_index));
            sections.push_back({static_cast<uint32_t>(text.size()), document.final_section});
            para_runs.push_back({static_cast<uint32_t>(kPageSize + text.size()), document.para_format(paragraph_index)});
            if (is_last) break;
            add_char('\r', document.closing_mark_format);
            add_char('\n', document.closing_mark_format);
            para_runs.push_back({static_cast<uint32_t>(kPageSize + text.size()), document.closing_para_format});
            continue;
        }
        if (is_last && !has_notes) break;
        if (!paragraph_text.empty() && is_break(paragraph_text.back())) continue;   // the break is the mark
        add_char('\r', document.mark_format(paragraph_index));
        add_char('\n', document.mark_format(paragraph_index));
        para_runs.push_back({static_cast<uint32_t>(kPageSize + text.size()), document.para_format(paragraph_index)});
    }
    const uint32_t text_end = static_cast<uint32_t>(kPageSize + text.size());
    para_runs.push_back({text_end + 1, document.has_final_section && !has_notes ? document.closing_para_format
                                                                                : document.para_format(document.size() - 1)});

    return encoded;
}

}  // namespace

bool is_word_file(std::string_view bytes) {
    if (bytes.size() < kPageSize) return false;
    uint16_t ident = read_u16(bytes, kIdentField);
    return ident == kWordIdent || ident == kWordIdentOle || ident == 0x6031 || ident == 0xBE00;
}

bool is_field(const FormatBytes& char_format) {
    return char_format.size() > 3 && (static_cast<unsigned char>(char_format[3]) & 0x40);
}

Document parse_word(std::string_view bytes, WordInfo& info) {
    if (!is_word_file(bytes)) damaged("not a Word document");
    const auto type = read_u16(bytes, kFileTypeField);
    if (type != 0) {
        const std::string kind = type == 1 ? "a glossary" : type == 2 ? "a style sheet" :
                                 type == 3 ? "a printer file" : "an unknown Word file type";
        throw std::runtime_error("This is " + kind + "; it cannot be opened as a document.");
    }
    if ((static_cast<unsigned char>(bytes[kAutosaveFlags]) & 2) != 0)
        throw std::runtime_error("This is an autosaved Word document. Its text is stored in pieces; "
                                 "it cannot be opened as a document.");
    // Write chapter 8.1: a non-zero word at byte 96 means Write, not Word.
    if (read_u16(bytes, kWritePageCountField) != 0) throw std::runtime_error("This is a Write file; it cannot be opened as a document.");

    const uint32_t text_end = read_u32(bytes, kTextEndField);
    if (text_end < kPageSize || text_end > bytes.size()) damaged("text length");
    const size_t char_format_page = (text_end + kPageSize - 1) / kPageSize;   // Write ch. 8.1
    const size_t para_format_page = read_u16(bytes, kParaFormatPageField);
    const size_t footnote_page = read_u16(bytes, kFootnotePageField);


    read_header_values(bytes, info);
    // Table pointers delimit complete pages; only pagination tables are caches.
    const size_t end_page = read_u16(bytes, kPageCountField);
    if (end_page * kPageSize > bytes.size() ||
        read_u16(bytes, kBufferTablePageField) != read_u16(bytes, kSummaryPageField))
        info.not_understood.push_back("Document tables have an unexpected size or order.");
    read_summary(bytes, info);
    std::vector<Run> char_runs, para_runs;
    try {
        if (para_format_page < char_format_page || para_format_page * kPageSize >= bytes.size() ||
            footnote_page <= para_format_page || footnote_page * kPageSize > bytes.size())
            damaged("paragraph table position");
        char_runs = read_format_pages(bytes, char_format_page, para_format_page, text_end);
        para_runs = read_format_pages(bytes, para_format_page, footnote_page, text_end + 1);
    } catch (const std::runtime_error& error) {
        info.not_understood.push_back(error.what());
    }
    if (char_runs.empty() || char_runs.back().run_end < text_end ||
        para_runs.empty() || para_runs.back().run_end < text_end)
        info.not_understood.push_back("Formatting tables do not cover all the document text.");
    check_format_properties(char_runs, para_runs, info);
    return read_document_text(bytes, text_end, char_runs, para_runs, info);
}

std::string format_word(const Document& document, const WordInfo& info, size_t& unencodable) {
    const auto encoded = encode_document_text(document, supported_code_page(info.code_page), unencodable);
    const auto& text = encoded.text;
    const uint32_t text_end = static_cast<uint32_t>(kPageSize + text.size());
    std::string output = write_header_values(info, text_end);
    output += text;
    output.resize((output.size() + kPageSize - 1) / kPageSize * kPageSize, static_cast<char>(0xDC));
    write_format_pages(output, encoded.char_runs, kPageSize, 0);
    const size_t para_format_page = output.size() / kPageSize;
    write_format_pages(output, encoded.para_runs, kPageSize, kParagraphHeightSize);
    write_anchors(output, document, text.size());
    const size_t section_page = write_sections(output, encoded.sections, text.size());
    const size_t summary_page = output.size() / kPageSize;
    write_summary(output, info, text.size());
    const size_t end_page = output.size() / kPageSize;
    if (end_page > 0xFFFF) throw std::runtime_error("Document too large to save");
    put16(output, kParaFormatPageField, static_cast<uint16_t>(para_format_page));
    put16(output, kSectionTablePageField, static_cast<uint16_t>(section_page));
    put16(output, kBufferTablePageField, static_cast<uint16_t>(summary_page));
    put16(output, kSummaryPageField, static_cast<uint16_t>(summary_page));
    put16(output, kPageCountField, static_cast<uint16_t>(end_page));
    return output;
}

}  // namespace ep
