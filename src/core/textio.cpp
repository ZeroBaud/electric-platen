#include "core/textio.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>

#include "core/codepage.hpp"
#include "core/utf8.hpp"

namespace ep {

Document parse_text(std::string_view bytes) {
    std::vector<std::u32string> paras;
    std::u32string text;
    if (is_utf8(bytes)) {
        text = from_utf8(bytes);
    } else {
        for (char c : bytes) text.push_back(decode_byte(static_cast<unsigned char>(c), 437));
    }
    std::u32string current;
    for (char32_t c : text) {
        if (c == U'\n') {
            paras.push_back(std::move(current));
            current.clear();
        } else if (c == U'\r') {
            // CR LF (DOS) and a lone CR both end at the LF or are dropped.
        } else if (c == U'\t') {
            current.append(4 - current.size() % 4, U' ');  // tabs become spaces until milestone 3
        } else if (c == U'\f') {
            // Form feeds are dropped; page breaks are laid out, not stored.
        } else {
            current.push_back(c);
        }
    }
    // A final line ending doesn't start another paragraph.
    if (!current.empty() || paras.empty()) paras.push_back(std::move(current));
    return Document(std::move(paras));
}

std::string format_text(const Document& doc) {
    std::string out;
    for (const auto& p : doc.paragraphs()) {
        out += to_utf8(p);
        out += '\n';
    }
    return out;
}

std::string read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("Can't open " + path);
    std::ostringstream buffer;
    buffer << in.rdbuf();
    return buffer.str();
}

void write_file(const std::string& path, std::string_view bytes) {
    // Write beside the target and rename, so a failed save never leaves half a file.
    const std::string temp = path + ".ep-saving";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out) throw std::runtime_error("Can't write " + path);
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        out.flush();
        if (!out) {
            out.close();
            std::remove(temp.c_str());
            throw std::runtime_error("Error writing " + path);
        }
    }
    std::error_code ec;
    std::filesystem::rename(temp, path, ec);
    if (ec) {
        std::remove(temp.c_str());
        throw std::runtime_error("Can't save " + path + ": " + ec.message());
    }
}

Document read_text_file(const std::string& path) { return parse_text(read_file(path)); }

void write_text_file(const std::string& path, const Document& doc) { write_file(path, format_text(doc)); }

}  // namespace ep
