#include "core/word_pages.hpp"

#include <algorithm>

namespace ep {

namespace {

// Where a positioned paragraph or picture stands is in the last 6 of the 108 bytes of paragraph
// properties. Word 5.5 writes all 108, but gives their length as 102, and reads them back the same way.
// Seen in files it saved with Format > Position, and in its own NEWS.DOC.
constexpr size_t kPositionedLength = 102;
constexpr size_t kPositionedSize = 108;
// What Word writes there for an ordinary paragraph: left (-80), in line (-70), one column wide (-90).
constexpr std::string_view kStandardPosition("\xB0\xFF\xBA\xFF\xA6\xFF", 6);

}  // namespace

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

}  // namespace ep
