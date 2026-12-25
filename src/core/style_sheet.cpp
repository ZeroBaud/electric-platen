#include "core/style_sheet.hpp"

#include <algorithm>
#include <stdexcept>

#include "core/codepage.hpp"
#include "core/word_pages.hpp"

namespace ep {

namespace {

constexpr uint16_t kStyleSheetType = 2;     // dty in the header.
constexpr size_t kFileTypeAt = 2, kTextEndAt = 14, kParagraphPageAt = 18, kAfterParagraphsAt = 20;
constexpr size_t kSummaryPageAt = 28, kPageCountAt = 106;
constexpr size_t kRecordSize = 32, kKeyAt = 1, kKeySize = 2, kRemarkAt = 3, kRemarkSize = 28;
constexpr int kFirstParagraphCode = 30, kFirstSectionCode = 105, kCodeLimit = 128; // MS 1989 "stc".

// The formatting of the record that starts at `position`.
FormatBytes format_at(const std::vector<Run>& runs, uint32_t position) {
    const auto run = std::upper_bound(runs.begin(), runs.end(), position,
                                      [](uint32_t value, const Run& candidate) { return value < candidate.run_end; });
    if (run == runs.end()) damaged("a style has no formatting");
    return run->format;
}

char small(char letter) { return letter >= 'A' && letter <= 'Z' ? static_cast<char>(letter - 'A' + 'a') : letter; }

} // namespace

StyleKind Style::kind() const {
    return code < kFirstParagraphCode ? StyleKind::Character : code < kFirstSectionCode ? StyleKind::Paragraph : StyleKind::Section;
}

const Style* StyleSheet::find(int code) const {
    const auto found = std::find_if(styles.begin(), styles.end(), [&](const Style& style) { return style.code == code; });
    return found == styles.end() ? nullptr : &*found;
}

const Style* StyleSheet::find_key(std::string_view key) const {
    const auto found = std::find_if(styles.begin(), styles.end(), [&](const Style& style) {
        return std::equal(style.key.begin(), style.key.end(), key.begin(), key.end(),
                          [](char first, char second) { return small(first) == small(second); });
    });
    return key.empty() || found == styles.end() ? nullptr : &*found;
}

std::string style_name(int code) {
    // Read off Word 5.5's Define Styles window, which showed the numbers 0, 1, 13, 19, 28, 30-42, 44, 45, 48,
    // 52, 88-94, 103 and 105-108. The numbered ones between them follow the same count.
    const auto numbered = [](const char* name, int number) { return name + (" " + std::to_string(number)); };
    switch (code) {
        case 0: return "Normal Character";
        case 13: return "Footnote Ref";
        case 19: return "Page Number";
        case 28: return "Summary Info";
        case kNormalParagraphStyle: return "Normal";
        case 39: return "Footnote";
        case 103: return "Header/Footer";
        case kFirstSectionCode: return "Normal Section";
        default: break;
    }
    if (code >= 1 && code <= 12) return numbered("Character", code);
    if (code >= 31 && code <= 38) return numbered("Paragraph", code - 30);
    if (code >= 40 && code <= 87) return numbered("Paragraph", code - 31); // Footnote took a place.
    if (code >= 88 && code <= 94) return numbered("Heading", code - 87);
    if (code > kFirstSectionCode && code < kCodeLimit) return numbered("Section", code - kFirstSectionCode);
    return {};
}

bool is_style_sheet(std::string_view bytes) {
    return is_word_file(bytes) && read_u16(bytes, kFileTypeAt) == kStyleSheetType;
}

StyleSheet parse_style_sheet(std::string_view bytes) {
    if (!is_style_sheet(bytes)) throw std::runtime_error("This is not a Word style sheet.");
    StyleSheet sheet;
    read_header_values(bytes, sheet.info);
    read_summary(bytes, sheet.info);
    const uint32_t text_end = read_u32(bytes, kTextEndAt);
    if (text_end < kPageSize || text_end > bytes.size() || (text_end - kPageSize) % kRecordSize) damaged("style sheet length");
    const size_t character_page = (text_end + kPageSize - 1) / kPageSize;
    const size_t paragraph_page = read_u16(bytes, kParagraphPageAt), after = read_u16(bytes, kAfterParagraphsAt);
    if (paragraph_page < character_page || after < paragraph_page || after * kPageSize > bytes.size()) damaged("style sheet tables");
    const auto characters = read_format_pages(bytes, character_page, paragraph_page, text_end);
    const auto paragraphs = read_format_pages(bytes, paragraph_page, after, text_end);
    const int code_page = supported_code_page(sheet.info.code_page);
    for (uint32_t record = kPageSize; record < text_end; record += kRecordSize) {
        const auto text = bytes.substr(record, kRecordSize);
        Style style;
        style.code = static_cast<unsigned char>(text[0]);
        if (style.code >= kCodeLimit) sheet.info.not_understood.push_back("A style has an unexplained number.");
        if (text.back() != '\n') sheet.info.not_understood.push_back("A style's record has an unexplained ending.");
        style.key = std::string(text.substr(kKeyAt, kKeySize));
        while (!style.key.empty() && (style.key.back() == ' ' || style.key.back() == '\0')) style.key.pop_back();
        auto remark = text.substr(kRemarkAt, kRemarkSize);
        while (!remark.empty() && remark.back() == ' ') remark.remove_suffix(1);
        for (const char letter : remark) style.remark.push_back(decode_byte(static_cast<unsigned char>(letter), code_page));
        style.characters = format_at(characters, record);
        style.paragraph = format_at(paragraphs, record);
        // The lone zero byte only says "all standard": see stored_format.
        for (auto* format : {&style.characters, &style.paragraph})
            if (*format == FormatBytes(1, '\0')) format->clear();
        sheet.styles.push_back(std::move(style));
    }
    return sheet;
}

// Real Word 5.5 hangs on a sheet that marks a style as having no stored formatting, which is
// fine in a document. Word's own sheets hold one zero byte there instead, meaning "all standard".
static FormatBytes stored_format(const FormatBytes& format) {
    return format.empty() ? FormatBytes(1, '\0') : format;
}

std::string format_style_sheet(const StyleSheet& sheet) {
    if (!sheet.info.not_understood.empty())
        throw std::runtime_error("This style sheet holds something Electric Platen doesn't know, so saving would lose it: " +
                                 sheet.info.not_understood.front());
    const int code_page = supported_code_page(sheet.info.code_page);
    std::string text;
    std::vector<Run> characters, paragraphs;
    for (const auto& style : sheet.styles) {
        if (style.code < 0 || style.code >= kCodeLimit || style.key.size() > kKeySize || style.remark.size() > kRemarkSize)
            throw std::runtime_error("A style's key or remark is too long to save");
        std::string record(kRecordSize, ' ');
        record.front() = static_cast<char>(style.code);
        record.back() = '\n';
        record.replace(kKeyAt, style.key.size(), style.key);
        for (size_t letter = 0; letter < style.remark.size(); ++letter) {
            const auto byte = encode_char(style.remark[letter], code_page);
            if (!byte) throw std::runtime_error("A style's remark has a character Word can't store");
            record[kRemarkAt + letter] = static_cast<char>(*byte);
        }
        text += record;
        const auto end = static_cast<uint32_t>(kPageSize + text.size());
        characters.push_back({end, stored_format(style.characters)});
        paragraphs.push_back({end, stored_format(style.paragraph)});
    }
    std::string output = write_header_values(sheet.info, static_cast<uint32_t>(kPageSize + text.size()));
    put16(output, kFileTypeAt, kStyleSheetType);
    const auto fill_page = [&] { output.resize((output.size() + kPageSize - 1) / kPageSize * kPageSize, static_cast<char>(0xDC)); };
    output += text;
    fill_page();
    write_format_pages(output, characters, kPageSize, 0);
    const auto page = [&] { return static_cast<uint16_t>(output.size() / kPageSize); };
    put16(output, kParagraphPageAt, page());
    write_format_pages(output, paragraphs, kPageSize, 0); // Unlike a document's, these hold no line heights.
    for (size_t field = kAfterParagraphsAt; field <= kSummaryPageAt; field += 2) put16(output, field, page()); // No other tables.
    write_summary(output, sheet.info, text.size());
    put16(output, kPageCountAt, page());
    return output;
}

} // namespace ep
