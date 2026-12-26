#include "core/utf8.hpp"

namespace ep {

std::u32string from_utf8(std::string_view bytes) {
    std::u32string text;
    text.reserve(bytes.size());
    size_t position = 0;
    while (position < bytes.size()) {
        unsigned char first_byte = static_cast<unsigned char>(bytes[position]);
        // The first byte says how many more follow it; -1 if it can't start a character.
        int extra_bytes = first_byte < 0x80          ? 0
                        : (first_byte >> 5) == 0x6  ? 1
                        : (first_byte >> 4) == 0xE  ? 2
                        : (first_byte >> 3) == 0x1E ? 3
                                                    : -1;
        // Its low bits are the start of the code point; each later byte adds six more.
        char32_t code_point = extra_bytes == 0 ? first_byte
                            : extra_bytes == 1 ? (first_byte & 0x1F)
                            : extra_bytes == 2 ? (first_byte & 0x0F)
                                               : (first_byte & 0x07);
        // Valid lead byte, and all its continuation bytes are present.
        bool valid = extra_bytes >= 0 && position + static_cast<size_t>(extra_bytes) < bytes.size();
        if (valid && extra_bytes > 0) {
            for (int extra_index = 1; valid && extra_index <= extra_bytes; ++extra_index) {
                unsigned char next_byte = static_cast<unsigned char>(bytes[position + extra_index]);
                if ((next_byte & 0xC0) != 0x80) valid = false;
                else code_point = (code_point << 6) | (next_byte & 0x3F);
            }
            // Reject overlong forms and surrogates.
            if (valid && ((extra_bytes == 1 && code_point < 0x80) || (extra_bytes == 2 && code_point < 0x800) ||
                       (extra_bytes == 3 && code_point < 0x10000) ||
                       (code_point >= 0xD800 && code_point <= 0xDFFF) || code_point > 0x10FFFF))
                valid = false;
        }
        if (!valid) {
            text.push_back(first_byte);  // Latin-1 fallback for a stray byte
            ++position;
            continue;
        }
        text.push_back(code_point);
        position += extra_bytes + 1;
    }
    return text;
}

bool is_utf8(std::string_view bytes) {
    // Valid exactly when decoding never needs the Latin-1 fallback, which is
    // the only way a decoded value below 0x100 can come from a byte >= 0x80.
    std::u32string decoded = from_utf8(bytes);
    size_t high_bytes = 0, encoded = 0;
    for (unsigned char byte : bytes) high_bytes += byte >= 0x80;
    for (char32_t code_point : decoded)
        encoded += code_point < 0x80 ? 0 : code_point < 0x800 ? 2 : code_point < 0x10000 ? 3 : 4;
    return high_bytes == encoded;
}

std::string to_utf8(std::u32string_view text) {
    std::string bytes;
    bytes.reserve(text.size());
    for (char32_t code_point : text) {
        if (code_point < 0x80) {
            bytes.push_back(static_cast<char>(code_point));
        } else if (code_point < 0x800) {
            bytes.push_back(static_cast<char>(0xC0 | (code_point >> 6)));
            bytes.push_back(static_cast<char>(0x80 | (code_point & 0x3F)));
        } else if (code_point < 0x10000) {
            bytes.push_back(static_cast<char>(0xE0 | (code_point >> 12)));
            bytes.push_back(static_cast<char>(0x80 | ((code_point >> 6) & 0x3F)));
            bytes.push_back(static_cast<char>(0x80 | (code_point & 0x3F)));
        } else {
            bytes.push_back(static_cast<char>(0xF0 | (code_point >> 18)));
            bytes.push_back(static_cast<char>(0x80 | ((code_point >> 12) & 0x3F)));
            bytes.push_back(static_cast<char>(0x80 | ((code_point >> 6) & 0x3F)));
            bytes.push_back(static_cast<char>(0x80 | (code_point & 0x3F)));
        }
    }
    return bytes;
}

}  // namespace ep
