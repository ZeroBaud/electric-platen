#pragma once
// What a picture file is, told from its first bytes, and how a document names it.
#include <filesystem>
#include <string>
#include <vector>

namespace ep {
// A picture file as Insert > Picture needs it. The picture itself is not read.
struct PictureFile {
    std::string kind; // One of picture_kinds(), or empty when the first bytes don't tell.
    int across = 0;   // Shape of the picture, in any unit; zero when the file doesn't say.
    int down = 0;
};
// The names Word 5.5 itself writes at the end of a picture link.
const std::vector<std::string>& picture_kinds();
// Tell the kind and shape from the beginning of a file.
PictureFile recognize_picture(const std::string& first_bytes);
// Read just enough of a file to recognize it. Throws when it can't be read.
PictureFile read_picture_file(const std::string& path);
// The name to store: short for a file beside or below the document, otherwise its whole path.
std::string picture_link_name(const std::filesystem::path& picture, const std::filesystem::path& document);
// Where a stored name leads, seen from the document's folder. DOS names use backslashes.
std::filesystem::path picture_link_path(const std::string& name, const std::filesystem::path& document);
} // namespace ep
