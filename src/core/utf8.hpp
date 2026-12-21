#pragma once
// UTF-8 to and from code points. Text is held as code points (std::u32string)
// so the cursor and word wrap count characters, not bytes.
#include <string>
#include <string_view>

namespace ep {

// Bytes that aren't valid UTF-8 are read as Latin-1, so no data is lost.
std::u32string from_utf8(std::string_view bytes);
std::string to_utf8(std::u32string_view text);
bool is_utf8(std::string_view bytes);   // true if every byte sequence is valid UTF-8

}  // namespace ep
