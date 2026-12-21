#include "core/utf8.hpp"

namespace ep {

std::u32string from_utf8(std::string_view s) {
    std::u32string out;
    out.reserve(s.size());
    size_t i = 0;
    while (i < s.size()) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        int extra = c < 0x80 ? 0 : (c >> 5) == 0x6 ? 1 : (c >> 4) == 0xE ? 2 : (c >> 3) == 0x1E ? 3 : -1;
        char32_t cp = extra == 0 ? c : extra == 1 ? (c & 0x1F) : extra == 2 ? (c & 0x0F) : (c & 0x07);
        // Valid lead byte, and all its continuation bytes are present.
        bool ok = extra >= 0 && i + static_cast<size_t>(extra) < s.size();
        if (ok && extra > 0) {
            for (int k = 1; ok && k <= extra; ++k) {
                unsigned char n = static_cast<unsigned char>(s[i + k]);
                if ((n & 0xC0) != 0x80) ok = false;
                else cp = (cp << 6) | (n & 0x3F);
            }
            // Reject overlong forms and surrogates.
            if (ok && ((extra == 1 && cp < 0x80) || (extra == 2 && cp < 0x800) || (extra == 3 && cp < 0x10000) ||
                       (cp >= 0xD800 && cp <= 0xDFFF) || cp > 0x10FFFF))
                ok = false;
        }
        if (!ok) {
            out.push_back(c);  // Latin-1 fallback for a stray byte
            ++i;
            continue;
        }
        out.push_back(cp);
        i += extra + 1;
    }
    return out;
}

bool is_utf8(std::string_view s) {
    // Valid exactly when decoding never needs the Latin-1 fallback, which is
    // the only way a decoded value below 0x100 can come from a byte >= 0x80.
    std::u32string t = from_utf8(s);
    size_t high_bytes = 0, encoded = 0;
    for (unsigned char c : s) high_bytes += c >= 0x80;
    for (char32_t c : t) encoded += c < 0x80 ? 0 : c < 0x800 ? 2 : c < 0x10000 ? 3 : 4;
    return high_bytes == encoded;
}

std::string to_utf8(std::u32string_view t) {
    std::string out;
    out.reserve(t.size());
    for (char32_t c : t) {
        if (c < 0x80) {
            out.push_back(static_cast<char>(c));
        } else if (c < 0x800) {
            out.push_back(static_cast<char>(0xC0 | (c >> 6)));
            out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
        } else if (c < 0x10000) {
            out.push_back(static_cast<char>(0xE0 | (c >> 12)));
            out.push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xF0 | (c >> 18)));
            out.push_back(static_cast<char>(0x80 | ((c >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
        }
    }
    return out;
}

}  // namespace ep
