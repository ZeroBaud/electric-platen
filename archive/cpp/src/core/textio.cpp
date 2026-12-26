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
    std::vector<std::u32string> paragraphs;
    std::u32string text;
    if (is_utf8(bytes)) {
        text = from_utf8(bytes);
    } else {
        for (char byte : bytes) text.push_back(decode_byte(static_cast<unsigned char>(byte), 437));
    }
    std::u32string current;
    for (char32_t character : text) {
        if (character == U'\n') {
            paragraphs.push_back(std::move(current));
            current.clear();
        } else if (character == U'\r') {
            // CR LF (DOS) and a lone CR both end at the LF or are dropped.
        } else if (character == U'\t') {
            current.append(4 - current.size() % 4, U' ');  // tabs become spaces in plain text
        } else if (character == U'\f') {
            // Form feeds are dropped; page breaks are laid out, not stored.
        } else {
            current.push_back(character);
        }
    }
    // A final line ending doesn't start another paragraph.
    if (!current.empty() || paragraphs.empty()) paragraphs.push_back(std::move(current));
    return Document(std::move(paragraphs));
}

std::string format_text(const Document& document) {
    std::string output;
    // Internal section markers are not Unicode; plain text stores them as form
    // feeds, just as Word does, until section saving is implemented.
    for (std::u32string paragraph : document.paragraphs()) {
        for (char32_t& character : paragraph) character = stored_char(character);
        output += to_utf8(paragraph);
        output += '\n';
    }
    return output;
}

std::string read_file(const std::string& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("Can't open " + path);
    std::ostringstream buffer;
    buffer << input.rdbuf();
    return buffer.str();
}

void write_file(const std::string& path, std::string_view bytes) {
    // Write beside the target and rename, so a failed save never leaves half a file.
#if defined(__DJGPP__)
    // DOS without long names needs an unused 8.3 sibling, never an appended suffix.
    std::string temporary_path;
    for (unsigned candidate = 0; candidate < 1000000; ++candidate) {
        char name[13];
        std::snprintf(name, sizeof(name), "EP%06u.TMP", candidate);
        temporary_path = (std::filesystem::path(path).parent_path() / name).string();
        if (!std::filesystem::exists(temporary_path)) break;
        temporary_path.clear();
    }
    if (temporary_path.empty()) throw std::runtime_error("No temporary name for " + path);
#else
    const std::string temporary_path = path + ".ep-saving";
#endif
    {
        std::ofstream output(temporary_path, std::ios::binary | std::ios::trunc);
        if (!output) throw std::runtime_error("Can't write " + path);
        output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        output.flush();
        if (!output) {
            output.close();
            std::remove(temporary_path.c_str());
            throw std::runtime_error("Error writing " + path);
        }
    }
    std::error_code error;
    std::filesystem::rename(temporary_path, path, error);
    if (error) {
        std::remove(temporary_path.c_str());
        throw std::runtime_error("Can't save " + path + ": " + error.message());
    }
}

Document read_text_file(const std::string& path) { return parse_text(read_file(path)); }

void write_text_file(const std::string& path, const Document& document) { write_file(path, format_text(document)); }

}  // namespace ep
