#pragma once
// The parts that every kind of Word file shares: documents (worddoc) and style sheets (style_sheet).
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "core/document.hpp"

namespace ep {

struct WordInfo;

// A Word file is made of 128-byte pages: a header page, the text, pages of
// character formatting, then pages of paragraph formatting.
constexpr size_t kPageSize = 128;

// Numbers in the file are stored low byte first.
inline uint16_t read_u16(std::string_view bytes, size_t offset) {
    return static_cast<uint16_t>(static_cast<unsigned char>(bytes[offset]) |
                                 static_cast<unsigned char>(bytes[offset + 1]) << 8);
}
inline uint32_t read_u32(std::string_view bytes, size_t offset) {
    return read_u16(bytes, offset) | static_cast<uint32_t>(read_u16(bytes, offset + 2)) << 16;
}
inline void put16(std::string& bytes, size_t offset, uint16_t value) {
    bytes[offset] = static_cast<char>(value & 0xFF);
    bytes[offset + 1] = static_cast<char>(value >> 8);
}
inline void put32(std::string& bytes, size_t offset, uint32_t value) {
    put16(bytes, offset, static_cast<uint16_t>(value & 0xFFFF));
    put16(bytes, offset + 2, static_cast<uint16_t>(value >> 16));
}

[[noreturn]] inline void damaged(const std::string& why) { throw std::runtime_error("Damaged Word file: " + why); }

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
std::vector<Run> read_format_pages(std::string_view bytes, size_t first_page, size_t last_page, uint32_t stop_at);

// Adds formatting pages holding `runs` to the end of `output`, in the layout
// read_format_pages describes. Runs fill a page from the top and formatting
// from the bottom, until they meet; identical formatting is stored once per
// page.
void write_format_pages(std::string& output, const std::vector<Run>& runs, uint32_t page_text_start, size_t height_size);

// The header page and the summary information, which are the same in both kinds of file.
void read_header_values(std::string_view bytes, WordInfo& info);
void read_summary(std::string_view bytes, WordInfo& info);
std::string write_header_values(const WordInfo& info, uint32_t text_end);
void write_summary(std::string& output, const WordInfo& info, size_t text_length);

}  // namespace ep
