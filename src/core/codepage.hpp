#pragma once
// DOS code pages: the character sets Word for DOS files (and DOS text files)
// are written in. 437 is the original IBM PC set; 850 is the Western
// European one. Other code pages are read as 437.
#include <optional>

namespace ep {

int supported_code_page(int code_page);                  // 850 stays 850; anything else is 437
char32_t decode_byte(unsigned char byte, int code_page);
std::optional<unsigned char> encode_char(char32_t character, int code_page);   // nothing if not in the code page

}  // namespace ep
