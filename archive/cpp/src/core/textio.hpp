#pragma once
// Plain text in and out. One line of the file is one paragraph. Files are read
// as UTF-8, or as DOS code page 437 if they aren't valid UTF-8, and written as
// UTF-8 with LF line ends.
#include <string>
#include <string_view>

#include "core/document.hpp"

namespace ep {

Document parse_text(std::string_view bytes);
std::string format_text(const Document& document);

std::string read_file(const std::string& path);                          // throws std::runtime_error
void write_file(const std::string& path, std::string_view bytes);         // throws; never leaves half a file

Document read_text_file(const std::string& path);                  // throws std::runtime_error
void write_text_file(const std::string& path, const Document& document);  // throws std::runtime_error

}  // namespace ep
