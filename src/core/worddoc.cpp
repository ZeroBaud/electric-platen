#include "core/worddoc.hpp"

#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <vector>

#include "core/codepage.hpp"

namespace ep {

namespace {

constexpr size_t kPage = 128;

// Header offsets (bytes). Write ch. 8.1 gives them in 16-bit words.
constexpr size_t kIdent = 0, kDty = 2, kTool = 4, kFcMac = 14, kPnPara = 18, kPnFntb = 20, kPnSep = 22,
                 kPnSetb = 24, kPnPgtb = 26, kPnSumd = 28;
// Word-for-DOS-only fields (Old File Viewer, checked against the samples).
constexpr size_t kStyleSheet = 0x1E, kStyleSheetEnd = 0x60, kWritePnMac = 0x60, kPrinter = 0x62,
                 kPrinterEnd = 0x6A, kPnMac = 0x6A, kVersion = 0x74, kCodePage = 0x7E;

constexpr uint16_t kWordIdent = 0xBE31, kWordIdentOle = 0xBE32, kWordTool = 0xAB00;
constexpr unsigned char kVersion55 = 7;   // what Word 5.5 writes in all its samples

uint16_t u16(std::string_view b, size_t o) {
    return static_cast<uint16_t>(static_cast<unsigned char>(b[o]) | static_cast<unsigned char>(b[o + 1]) << 8);
}
uint32_t u32(std::string_view b, size_t o) { return u16(b, o) | static_cast<uint32_t>(u16(b, o + 2)) << 16; }
void put16(std::string& b, size_t o, uint16_t v) {
    b[o] = static_cast<char>(v & 0xFF);
    b[o + 1] = static_cast<char>(v >> 8);
}
void put32(std::string& b, size_t o, uint32_t v) {
    put16(b, o, static_cast<uint16_t>(v & 0xFFFF));
    put16(b, o + 2, static_cast<uint16_t>(v >> 16));
}

[[noreturn]] void damaged(const std::string& why) { throw std::runtime_error("Damaged Word file: " + why); }

// One formatting run: covers the bytes up to (not including) fc_lim.
struct Run {
    uint32_t fc_lim;
    Props props;
};

// Reads the FOD pages in [first, last): each page is fcFirst, then FODs
// (fcLim u32, bfprop u16) from byte 4, FPROPs (count byte then bytes) at
// 4 + bfprop, and the FOD count in byte 127. bfprop 0xFFFF means default
// (not in the Write chapter; used by Word's own files).
std::vector<Run> read_fods(std::string_view b, size_t first, size_t last, uint32_t until) {
    std::vector<Run> runs;
    for (size_t pn = first; pn < last && (pn + 1) * kPage <= b.size(); ++pn) {
        std::string_view page = b.substr(pn * kPage, kPage);
        size_t count = static_cast<unsigned char>(page[127]);
        if (4 + count * 6 > 127) damaged("formatting page " + std::to_string(pn));
        for (size_t i = 0; i < count; ++i) {
            uint32_t fc_lim = u32(page, 4 + 6 * i);
            uint16_t bfprop = u16(page, 8 + 6 * i);
            Props props;
            if (bfprop != 0xFFFF) {
                size_t at = 4 + static_cast<size_t>(bfprop);
                if (at >= 127) damaged("formatting entry on page " + std::to_string(pn));
                size_t len = static_cast<unsigned char>(page[at]);
                if (at + 1 + len > 127) damaged("formatting entry on page " + std::to_string(pn));
                props.assign(page.substr(at + 1, len));
            }
            if (!runs.empty() && fc_lim <= runs.back().fc_lim) damaged("formatting out of order");
            runs.push_back({fc_lim, std::move(props)});
        }
        if (!runs.empty() && runs.back().fc_lim >= until) break;
    }
    return runs;
}

const Props& props_at(const std::vector<Run>& runs, uint32_t fc) {
    static const Props none;
    auto it = std::upper_bound(runs.begin(), runs.end(), fc, [](uint32_t f, const Run& r) { return f < r.fc_lim; });
    return it == runs.end() ? none : it->props;
}

// Packs runs into FOD pages, sharing identical FPROPs within a page.
void write_fods(std::string& out, const std::vector<Run>& runs, uint32_t fc_first) {
    size_t i = 0;
    do {
        std::string page(kPage, '\0');
        put32(page, 0, fc_first);
        std::vector<std::pair<Props, size_t>> placed;   // props and their bfprop
        size_t count = 0, low = 4, high = 127;          // FODs grow up, FPROPs down
        while (i < runs.size()) {
            const Run& r = runs[i];
            size_t bfprop = 0xFFFF;
            size_t need = 6;
            auto found = std::find_if(placed.begin(), placed.end(), [&](const auto& p) { return p.first == r.props; });
            if (!r.props.empty() && found == placed.end()) need += 1 + r.props.size();
            if (low + need > high) break;
            if (!r.props.empty()) {
                if (found != placed.end()) {
                    bfprop = found->second;
                } else {
                    high -= 1 + r.props.size();
                    page[high] = static_cast<char>(r.props.size());
                    page.replace(high + 1, r.props.size(), r.props);
                    bfprop = high - 4;
                    placed.emplace_back(r.props, bfprop);
                }
            }
            put32(page, low, r.fc_lim);
            put16(page, low + 4, static_cast<uint16_t>(bfprop));
            low += 6;
            ++count;
            fc_first = r.fc_lim;
            ++i;
        }
        if (count == 0 && i < runs.size()) throw std::runtime_error("Formatting too large to save");
        page[127] = static_cast<char>(count);
        out += page;
    } while (i < runs.size());
}

}  // namespace

bool is_word_file(std::string_view b) {
    if (b.size() < kPage) return false;
    uint16_t ident = u16(b, kIdent);
    return (ident == kWordIdent || ident == kWordIdentOle) && u16(b, kDty) == 0 && u16(b, kTool) == kWordTool;
}

bool is_special(const Props& chp) { return chp.size() > 3 && (static_cast<unsigned char>(chp[3]) & 0x40); }

Document parse_word(std::string_view b, WordInfo& info) {
    if (!is_word_file(b)) damaged("not a Word document");
    // Write chapter 8.1: a non-zero word at byte 96 means Write, not Word.
    if (u16(b, kWritePnMac) != 0) throw std::runtime_error("Microsoft Write files can't be opened yet");

    const uint32_t fc_mac = u32(b, kFcMac);
    if (fc_mac < kPage || fc_mac > b.size()) damaged("text length");
    const size_t pn_char = (fc_mac + kPage - 1) / kPage;   // Write ch. 8.1
    const size_t pn_para = u16(b, kPnPara);
    const size_t pn_fntb = u16(b, kPnFntb);
    if (pn_para < pn_char || pn_para * kPage >= b.size()) damaged("paragraph table position");

    info.header.assign(b.substr(0, kPage));
    info.code_page = supported_code_page(u16(b, kCodePage));
    // Anything after the paragraph pages (footnotes, page setup, summary...).
    info.has_extras = std::max<size_t>(u16(b, kPnMac), b.size() / kPage) > pn_fntb;

    const auto chars = read_fods(b, pn_char, pn_para, fc_mac);
    const auto paras = read_fods(b, pn_para, std::max(pn_fntb, pn_para + 1), fc_mac + 1);

    // Paragraphs end after CR LF or after a page/section break (FF). The
    // last paragraph's mark isn't stored: Word's own files give it a FOD
    // ending at fcMac + 1, one past the text.
    std::vector<ParagraphData> out;
    ParagraphData cur;
    auto finish = [&](uint32_t fc_mark, Props mark) {
        cur.pap = props_at(paras, fc_mark);
        cur.mark = std::move(mark);
        out.push_back(std::move(cur));
        cur = ParagraphData();
    };
    for (uint32_t fc = kPage; fc < fc_mac; ++fc) {
        unsigned char c = static_cast<unsigned char>(b[fc]);
        if (c == 13 && fc + 1 < fc_mac && b[fc + 1] == '\n') {
            finish(fc + 1, props_at(chars, fc));
            ++fc;
            continue;
        }
        cur.text.push_back(decode_byte(c, info.code_page));
        cur.chars.push_back(props_at(chars, fc));
        if (c == kPageBreak) finish(fc, Props());
    }
    finish(fc_mac, Props());
    return Document(std::move(out));
}

std::string format_word(const Document& doc, const WordInfo& info, size_t& unencodable) {
    unencodable = 0;
    const int cp = info.header.size() == kPage ? info.code_page : 437;

    // Text and the runs of character and paragraph formatting.
    std::string text;
    std::vector<Run> chars, paras;
    auto add_char = [&](unsigned char byte, const Props& p) {
        text.push_back(static_cast<char>(byte));
        uint32_t fc_lim = static_cast<uint32_t>(kPage + text.size());
        if (!chars.empty() && chars.back().props == p) chars.back().fc_lim = fc_lim;
        else chars.push_back({fc_lim, p});
    };
    for (size_t p = 0; p < doc.size(); ++p) {
        const auto& t = doc[p];
        const bool last = p + 1 == doc.size();
        for (size_t i = 0; i < t.size(); ++i) {
            auto byte = encode_char(t[i], cp);
            if (!byte) ++unencodable;
            add_char(byte.value_or('?'), doc.char_props(p, i));
            // A page break always ends a paragraph in Word, even one typed mid-paragraph.
            if (t[i] == kPageBreak)
                paras.push_back({static_cast<uint32_t>(kPage + text.size()), doc.para_props(p)});
        }
        if (last) break;
        if (!t.empty() && t.back() == kPageBreak) continue;   // the break is the mark
        add_char('\r', doc.mark_props(p));
        add_char('\n', doc.mark_props(p));
        paras.push_back({static_cast<uint32_t>(kPage + text.size()), doc.para_props(p)});
    }
    const uint32_t fc_mac = static_cast<uint32_t>(kPage + text.size());
    paras.push_back({fc_mac + 1, doc.para_props(doc.size() - 1)});

    // Header: the original's identity fields (style sheet, printer, version,
    // code page) are kept; page pointers are written fresh. Fields whose
    // meaning is unknown are left zero rather than copied stale.
    std::string out(kPage, '\0');
    put16(out, kIdent, kWordIdent);
    put16(out, kTool, kWordTool);
    out[kVersion] = static_cast<char>(kVersion55);
    put16(out, kCodePage, static_cast<uint16_t>(cp));
    if (info.header.size() == kPage) {
        out.replace(kStyleSheet, kStyleSheetEnd - kStyleSheet, info.header.substr(kStyleSheet, kStyleSheetEnd - kStyleSheet));
        out.replace(kPrinter, kPrinterEnd - kPrinter, info.header.substr(kPrinter, kPrinterEnd - kPrinter));
        out[kVersion] = info.header[kVersion];
        put16(out, kCodePage, u16(info.header, kCodePage));
    }
    put32(out, kFcMac, fc_mac);

    out += text;
    out.resize((out.size() + kPage - 1) / kPage * kPage, '\0');
    write_fods(out, chars, kPage);
    const size_t pn_para = out.size() / kPage;
    write_fods(out, paras, kPage);
    const size_t pn_end = out.size() / kPage;
    if (pn_end > 0xFFFF) throw std::runtime_error("Document too large to save");

    // No footnotes, bookmarks, sections, page table or summary: every pointer
    // to them names the end of the file, which the Write chapter defines as
    // "none".
    put16(out, kPnPara, static_cast<uint16_t>(pn_para));
    for (size_t o : {kPnFntb, kPnSep, kPnSetb, kPnPgtb, kPnSumd, kPnMac}) put16(out, o, static_cast<uint16_t>(pn_end));
    return out;
}

}  // namespace ep
